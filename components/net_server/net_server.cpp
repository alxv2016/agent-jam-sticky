#include "net_server/net_server.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_pm.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/pem.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "mdns.h"
#include "nvs.h"
#include "psa/crypto.h"

namespace net_server {

namespace {

constexpr const char *TAG = "net_server";
/* The TLS handshake runs on this task's stack: 8 KB held through the Wi-Fi test's 117 handshakes (STICKY_AGENT_DECK §12.7). */
constexpr uint32_t kStackBytes = 8192;
constexpr UBaseType_t kPriority = 4;
constexpr const char *kNvsKey = "tls_key";
constexpr const char *kNvsCert = "tls_cert";
/* A P-256 key's PEM is about 230 B and the certificate's about 450 B (302 B of DER, STICKY_AGENT_DECK §12.7). */
constexpr size_t kKeyPemBytes = 512;
constexpr size_t kCertPemBytes = 1024;
constexpr size_t kCertDerBytes = 1024;
/* How long a session's read, or the wait for a client, goes before looking at whether the server is stopping: lwIP's
 * shutdown() does nothing to a listening socket (its close acts only on a netconn in NETCONN_NONE), so a blocked
 * accept() is never woken, and stop() alone would leave the task listening until the next client came. */
constexpr int kReadWaitS = 1;
/* A handshake longer than this is dropped, and a write that cannot go out for this long ends the session: under
 * ESP-TLS's 10 s, so a stalled client holds the server no longer. */
constexpr uint32_t kHandshakeMs = 5000;
/* How long a session's task waits on the socket before it sends what is queued: a line queued waits no longer. */
constexpr int kPollMs = 50;
/* Lines waiting for the session's task; past it a line is dropped, as one the client never reads is. */
constexpr UBaseType_t kOutLines = 16;
constexpr const char *kChallenge = "agentdeck-challenge ";
constexpr const char *kAnswer = "agentdeck-answer ";
constexpr const char *kAuthOk = "agentdeck-ok\n";

struct Server {
    char nvs_namespace[16];
    char hostname[40];
    char service[24];
    char txt_key[16];   // the one TXT item the service is announced with; "" for none
    char txt_value[16];
    uint16_t port;
    ReadyFn on_ready;
    LineFn on_line;
    SessionFn on_session;
    uint8_t auth_key[kAuthKeyBytes]; // internal RAM, wiped as the task ends
    std::atomic<bool> up{false};     // an authenticated session
    QueueHandle_t out = nullptr;     // char *, each a line with its line end, in internal RAM: in the clear
    /* Set before the task is made and cleared by the task as it ends, last: running() never sees a task gone. */
    std::atomic<bool> alive{false};
    std::atomic<bool> stopping{false};
    /* The service is added to mDNS: set by the task once announced, cleared under `txt` before mdns_free(). set_txt()
     * holds `txt` across its check and its call into mDNS, so the task never frees mDNS under it — mdns_free() deletes
     * the service's own lock — and a call after the clear is told the service is not there. */
    bool announced = false;
    SemaphoreHandle_t txt = nullptr;
    StaticSemaphore_t txt_buf;
    /* The sockets stop() shuts: their numbers taken and set back to -1 under `fds`, so a socket closed by the task is
     * never shut by number after it — the number may already be another socket's. */
    int listen_fd = -1;
    int session_fd = -1;
    SemaphoreHandle_t fds = nullptr;
    StaticSemaphore_t fds_buf;
    /* Full speed for a handshake and its challenge: a caller's light sleep runs the CPU at 40 MHz, where a handshake's
     * signing would take several seconds against kHandshakeMs (STICKY_AGENT_DECK §12.7). Null without power management. */
    esp_pm_lock_handle_t full_speed = nullptr;
};

Server srv;

/* The full-speed lock held for a scope, or until release(). */
class FullSpeed {
public:
    FullSpeed() : held_(srv.full_speed != nullptr && esp_pm_lock_acquire(srv.full_speed) == ESP_OK) {}
    ~FullSpeed() { release(); }
    FullSpeed(const FullSpeed &) = delete;
    FullSpeed &operator=(const FullSpeed &) = delete;
    void release()
    {
        if (held_) {
            esp_pm_lock_release(srv.full_speed);
            held_ = false;
        }
    }

private:
    bool held_;
};
/* The identity, in internal RAM: the key is a secret kept for the session's life, so it stays off the PSRAM bus (the
 * bridge's lines, read and wiped at once, are what PSRAM holds — STICKY_AGENT_DECK §12.7). */
char key_pem[kKeyPemBytes];
char cert_pem[kCertPemBytes];
char fingerprint[kFingerprintChars + 1];

void to_hex(const uint8_t *bytes, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++) {
        std::snprintf(out + 2 * i, 3, "%02x", bytes[i]);
    }
}

/* The certificate's SHA-256 over its DER, as the bridge reads it off the session. */
bool fingerprint_of(const unsigned char *der, size_t len)
{
    uint8_t hash[32];
    size_t hash_len = 0;
    if (psa_hash_compute(PSA_ALG_SHA_256, der, len, hash, sizeof(hash), &hash_len) != PSA_SUCCESS) {
        return false;
    }
    to_hex(hash, sizeof(hash), fingerprint);
    return true;
}

/* A new key and a self-signed certificate for it, as PEM in key_pem and cert_pem. About half a second. None without
 * the certificate writer (kCanSign). */
bool make_identity()
{
#if !CONFIG_MBEDTLS_X509_CREATE_C
    ESP_LOGE(TAG, "no certificate writer in this build (CONFIG_MBEDTLS_X509_CREATE_C): no identity");
    return false;
#else
    psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attrs, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attrs, 256);
    psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_SIGN_MESSAGE | PSA_KEY_USAGE_EXPORT);
    psa_set_key_algorithm(&attrs, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t id = 0;
    if (psa_generate_key(&attrs, &id) != PSA_SUCCESS) {
        return false;
    }
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    int rc = mbedtls_pk_copy_from_psa(id, &pk);
    psa_destroy_key(id);
    if (rc == 0) {
        rc = mbedtls_pk_write_key_pem(&pk, reinterpret_cast<unsigned char *>(key_pem), sizeof(key_pem));
    }
    mbedtls_x509write_cert crt;
    mbedtls_x509write_crt_init(&crt);
    mbedtls_x509write_crt_set_version(&crt, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_subject_key(&crt, &pk);
    mbedtls_x509write_crt_set_issuer_key(&crt, &pk);
    mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
    unsigned char serial[8];
    esp_fill_random(serial, sizeof(serial));
    serial[0] &= 0x7f; // a positive serial
    if (rc == 0) rc = mbedtls_x509write_crt_set_subject_name(&crt, "CN=agentdeck");
    if (rc == 0) rc = mbedtls_x509write_crt_set_issuer_name(&crt, "CN=agentdeck");
    if (rc == 0) rc = mbedtls_x509write_crt_set_serial_raw(&crt, serial, sizeof(serial));
    /* The deck keeps no clock, so the window is wide; the bridge pins the certificate, never its dates. */
    if (rc == 0) rc = mbedtls_x509write_crt_set_validity(&crt, "20260101000000", "20760101000000");
    if (rc == 0) rc = mbedtls_x509write_crt_set_basic_constraints(&crt, 0, -1);
    static unsigned char der_buf[kCertDerBytes];
    const int der_len = rc == 0 ? mbedtls_x509write_crt_der(&crt, der_buf, sizeof(der_buf)) : rc;
    mbedtls_x509write_crt_free(&crt);
    mbedtls_pk_free(&pk);
    if (der_len <= 0) {
        ESP_LOGE(TAG, "certificate: -0x%x", -der_len);
        return false;
    }
    /* Written at the buffer's end; the PEM is made from these bytes, so the fingerprint is of the certificate served. */
    const unsigned char *der = der_buf + sizeof(der_buf) - der_len;
    size_t olen = 0;
    if (mbedtls_pem_write_buffer("-----BEGIN CERTIFICATE-----\n", "-----END CERTIFICATE-----\n", der, der_len,
                                 reinterpret_cast<unsigned char *>(cert_pem), sizeof(cert_pem), &olen) != 0) {
        return false;
    }
    return fingerprint_of(der, der_len);
#endif
}

/* The fingerprint of a certificate loaded from NVS. */
bool fingerprint_of_pem()
{
    mbedtls_x509_crt crt;
    mbedtls_x509_crt_init(&crt);
    const bool ok = mbedtls_x509_crt_parse(&crt, reinterpret_cast<const unsigned char *>(cert_pem),
                                           std::strlen(cert_pem) + 1) == 0 &&
                    fingerprint_of(crt.raw.p, crt.raw.len);
    mbedtls_x509_crt_free(&crt);
    return ok;
}

/* The identity kept in NVS, or a new one made and kept. */
bool load_or_make_identity()
{
    if (psa_crypto_init() != PSA_SUCCESS) {
        return false;
    }
    nvs_handle_t nvs = 0;
    if (nvs_open(srv.nvs_namespace, NVS_READWRITE, &nvs) != ESP_OK) {
        return false;
    }
    size_t key_len = sizeof(key_pem);
    size_t cert_len = sizeof(cert_pem);
    bool ok = nvs_get_str(nvs, kNvsKey, key_pem, &key_len) == ESP_OK &&
              nvs_get_str(nvs, kNvsCert, cert_pem, &cert_len) == ESP_OK && fingerprint_of_pem();
    if (ok) {
        ESP_LOGI(TAG, "identity loaded");
    } else {
        const int64_t t0 = esp_timer_get_time();
        ok = make_identity() && nvs_set_str(nvs, kNvsKey, key_pem) == ESP_OK &&
             nvs_set_str(nvs, kNvsCert, cert_pem) == ESP_OK && nvs_commit(nvs) == ESP_OK;
        ESP_LOGI(TAG, "identity %s in %lld ms", ok ? "made and kept" : "not made",
                 static_cast<long long>((esp_timer_get_time() - t0) / 1000));
    }
    nvs_close(nvs);
    return ok;
}

bool announce()
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (sta == nullptr || mdns_init() != ESP_OK) {
        return false;
    }
    /* The TXT item with the service, so it is there from the first announcement (the agent deck's `use=0`). */
    mdns_txt_item_t txt[1] = {{srv.txt_key, srv.txt_value}};
    const bool has_txt = srv.txt_key[0] != '\0';
    if (mdns_hostname_set(srv.hostname) != ESP_OK ||
        mdns_service_add(nullptr, srv.service, "_tcp", srv.port, has_txt ? txt : nullptr, has_txt ? 1 : 0) != ESP_OK) {
        mdns_free();
        return false;
    }
    xSemaphoreTake(srv.txt, portMAX_DELAY);
    srv.announced = true;
    xSemaphoreGive(srv.txt);
    mdns_netif_action(sta, static_cast<mdns_event_actions_t>(MDNS_EVENT_ENABLE_IP4 | MDNS_EVENT_ANNOUNCE_IP4));
    return true;
}

int listen_on(uint16_t port)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) {
        return -1;
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    timeval tv = {};
    tv.tv_sec = kReadWaitS; // accept() returns this often with no client, for the task to see a stop()
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0 || listen(fd, 1) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Under `fds`: a socket's number set, or taken back (-1) for the task to close it. */
void hold(int &slot, int fd)
{
    xSemaphoreTake(srv.fds, portMAX_DELAY);
    slot = fd;
    xSemaphoreGive(srv.fds);
}

/* Zeroes `n` bytes through a volatile pointer, so the compiler keeps the stores. */
void wipe(char *p, size_t n)
{
    volatile char *v = p;
    for (size_t i = 0; i < n; i++) {
        v[i] = '\0';
    }
}

/* A session's socket and what has come in on it, not yet a whole line. */
struct Session {
    esp_tls_t *tls;
    int fd;
    char *buf; // kMaxLine + 1, PSRAM: a line in the clear can carry the Wi-Fi password and pairing key, so each is
               // wiped once handed on (take_lines()), and the whole buffer as the session ends
    size_t have;
    bool overlong; // a line past kMaxLine: dropped whole, up to its line end, as the cable drops one
};

/* What came in: TLS's buffered bytes, else the socket's within `wait_ms`. Bytes read, 0 for none, -1 when it ended. */
int read_some(Session &s, int wait_ms)
{
    if (esp_tls_get_bytes_avail(s.tls) <= 0) {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(s.fd, &ready);
        timeval tv = {};
        tv.tv_sec = wait_ms / 1000;
        tv.tv_usec = (wait_ms % 1000) * 1000;
        const int n = select(s.fd + 1, &ready, nullptr, nullptr, &tv);
        if (n < 0) {
            ESP_LOGW(TAG, "a session's socket failed (errno %d)", errno); // why it ends: the log keeps no other trace
            return -1;
        }
        if (n == 0) {
            return 0;
        }
    }
    if (s.have >= kMaxLine) {
        if (!s.overlong) {
            ESP_LOGW(TAG, "a line over %u B: dropped", static_cast<unsigned>(kMaxLine)); // once a line, not a chunk
        }
        wipe(s.buf, s.have);
        s.have = 0;
        s.overlong = true;
    }
    const ssize_t n = esp_tls_conn_read(s.tls, s.buf + s.have, kMaxLine - s.have);
    if (n == ESP_TLS_ERR_SSL_WANT_READ || n == ESP_TLS_ERR_SSL_WANT_WRITE ||
        (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
        return 0;
    }
    if (n == 0) {
        ESP_LOGI(TAG, "the client ended the session");
        return -1;
    }
    if (n < 0) {
        ESP_LOGW(TAG, "a session's read failed (-0x%x, errno %d)", static_cast<unsigned>(-n), errno);
        return -1;
    }
    s.have += static_cast<size_t>(n);
    return static_cast<int>(n);
}

/* The whole lines in, each to `each` without its line end ("\r\n" or "\n"), NUL-terminated; the rest kept. */
template <typename Fn> void take_lines(Session &s, Fn each)
{
    size_t start = 0;
    for (size_t i = 0; i < s.have; i++) {
        if (s.buf[i] != '\n') {
            continue;
        }
        size_t end = i;
        if (end > start && s.buf[end - 1] == '\r') {
            end--;
        }
        s.buf[end] = '\0';
        if (s.overlong) {
            s.overlong = false; // the tail of a line already dropped
        } else {
            each(s.buf + start, end - start);
        }
        start = i + 1;
    }
    std::memmove(s.buf, s.buf + start, s.have - start);
    s.have -= start;
    wipe(s.buf + s.have, start); // the lines handed on, gone from the buffer
}

bool write_all(Session &s, const char *data, size_t len)
{
    const int64_t give_up = esp_timer_get_time() + int64_t{kHandshakeMs} * 1000;
    size_t sent = 0;
    while (sent < len) {
        const ssize_t w = esp_tls_conn_write(s.tls, data + sent, len - sent);
        if (w == ESP_TLS_ERR_SSL_WANT_READ || w == ESP_TLS_ERR_SSL_WANT_WRITE ||
            (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))) {
            if (esp_timer_get_time() > give_up || srv.stopping.load()) {
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        if (w <= 0) {
            return false;
        }
        sent += static_cast<size_t>(w);
    }
    return true;
}

bool from_hex(const char *hex, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        unsigned v = 0;
        for (int k = 0; k < 2; k++) {
            const char c = hex[2 * i + k];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (d < 0) {
                return false;
            }
            v = v * 16 + static_cast<unsigned>(d);
        }
        out[i] = static_cast<uint8_t>(v);
    }
    return hex[2 * n] == '\0';
}

/* Whether `hex` is the HMAC-SHA256 of `nonce` under the pairing's key, compared in constant time by PSA. */
bool answer_holds(const uint8_t *nonce, size_t nonce_len, const char *hex)
{
    uint8_t mac[32];
    if (!from_hex(hex, mac, sizeof(mac))) {
        return false;
    }
    psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attrs, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attrs, kAuthKeyBytes * 8);
    psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&attrs, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_key_id_t id = 0;
    if (psa_import_key(&attrs, srv.auth_key, kAuthKeyBytes, &id) != PSA_SUCCESS) {
        return false;
    }
    const bool ok = psa_mac_verify(id, PSA_ALG_HMAC(PSA_ALG_SHA_256), nonce, nonce_len, mac, sizeof(mac)) == PSA_SUCCESS;
    psa_destroy_key(id);
    return ok;
}

/* The challenge sent and its answer awaited, kAuthMs at most. */
bool authenticate(Session &s)
{
    uint8_t nonce[32];
    esp_fill_random(nonce, sizeof(nonce));
    char line[96];
    std::snprintf(line, sizeof(line), "%s", kChallenge);
    to_hex(nonce, sizeof(nonce), line + std::strlen(line));
    std::strcat(line, "\n");
    if (!write_all(s, line, std::strlen(line))) {
        return false;
    }
    const int64_t give_up = esp_timer_get_time() + int64_t{kAuthMs} * 1000;
    bool answered = false;
    bool ok = false;
    while (!answered && !srv.stopping.load() && esp_timer_get_time() < give_up) {
        if (read_some(s, kPollMs) < 0) {
            return false;
        }
        take_lines(s, [&](const char *l, size_t len) {
            if (!answered && len > std::strlen(kAnswer) && std::strncmp(l, kAnswer, std::strlen(kAnswer)) == 0) {
                answered = true;
                ok = answer_holds(nonce, sizeof(nonce), l + std::strlen(kAnswer));
            }
        });
    }
    if (!ok) {
        ESP_LOGW(TAG, "a session %s: closed", answered ? "answered the challenge wrongly" : "did not answer the challenge");
        return false;
    }
    return write_all(s, kAuthOk, std::strlen(kAuthOk));
}

void drop_queued()
{
    char *line = nullptr;
    while (srv.out != nullptr && xQueueReceive(srv.out, &line, 0) == pdTRUE) {
        heap_caps_free(line);
    }
}

/* An authenticated session's lines: in to on_line, out from the queue, until it ends or the server stops. */
void carry(Session &s)
{
    drop_queued(); // lines queued for a session before this one are not this one's
    srv.up.store(true);
    if (srv.on_session != nullptr) {
        srv.on_session(true);
    }
    bool open = true;
    while (open && !srv.stopping.load()) {
        if (read_some(s, kPollMs) < 0) {
            break;
        }
        take_lines(s, [](const char *l, size_t len) {
            if (srv.on_line != nullptr) {
                srv.on_line(l, len);
            }
        });
        char *line = nullptr;
        while (open && xQueueReceive(srv.out, &line, 0) == pdTRUE) {
            open = write_all(s, line, std::strlen(line));
            heap_caps_free(line);
        }
        if (!open && !srv.stopping.load()) { // a write cut short by a stop is the stop's, logged below
            ESP_LOGW(TAG, "a session's write failed or stalled %u ms", static_cast<unsigned>(kHandshakeMs));
        }
    }
    if (srv.stopping.load()) {
        ESP_LOGI(TAG, "the server stopping ends the session");
    }
    srv.up.store(false);
    if (srv.on_session != nullptr) {
        srv.on_session(false);
    }
    drop_queued();
}

/* One session: the handshake, the challenge, then its lines carried until the client goes or the server stops
 * (STICKY_AGENT_DECK §12.7). The task closes the socket itself: ESP-TLS's session delete frees the TLS context and leaves the
 * socket open. */
void serve(int fd)
{
    timeval tv = {};
    tv.tv_sec = kReadWaitS;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    hold(srv.session_fd, fd);
    esp_tls_t *tls = esp_tls_init();
    char *buf = nullptr;
    if (tls == nullptr) {
        ESP_LOGE(TAG, "no memory for a session");
    } else {
        esp_tls_cfg_server_t cfg = {};
        cfg.servercert_buf = reinterpret_cast<const unsigned char *>(cert_pem);
        cfg.servercert_bytes = std::strlen(cert_pem) + 1;
        cfg.serverkey_buf = reinterpret_cast<const unsigned char *>(key_pem);
        cfg.serverkey_bytes = std::strlen(key_pem) + 1;
        cfg.tls_handshake_timeout_ms = kHandshakeMs;
        FullSpeed fast; /* the handshake and the challenge only: the session's lines carry at whatever speed the deck runs */
        const int64_t t0 = esp_timer_get_time();
        if (esp_tls_server_session_create(&cfg, fd, tls) != 0) {
            ESP_LOGW(TAG, "a handshake failed");
        } else {
            ESP_LOGI(TAG, "session open, handshake %lld ms",
                     static_cast<long long>((esp_timer_get_time() - t0) / 1000));
            /* THE DECRYPTED LINES IN PSRAM, 50 KB kept out of internal RAM, which TLS needs: the bridge's lines come
             * in the clear here, a Wi-Fi join's password and pairing key among them, so each is wiped once handed on
             * and the buffer as the session ends (STICKY_AGENT_DECK §12.7). Taken only now, after the handshake. */
            buf = static_cast<char *>(heap_caps_calloc(1, kMaxLine + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (buf == nullptr) {
                ESP_LOGE(TAG, "no memory for a session's lines");
            } else {
                Session s = {tls, fd, buf, 0, false};
                const bool answered = authenticate(s);
                fast.release();
                if (answered) {
                    ESP_LOGI(TAG, "session answered the challenge");
                    carry(s);
                }
            }
            auto *ssl = static_cast<mbedtls_ssl_context *>(esp_tls_get_ssl_context(tls));
            if (ssl != nullptr) {
                mbedtls_ssl_close_notify(ssl); // the client hears the session end, not a reset
            }
            ESP_LOGI(TAG, "session closed");
        }
    }
    if (tls != nullptr) {
        esp_tls_server_session_delete(tls);
    }
    if (buf != nullptr) {
        wipe(buf, kMaxLine + 1);
    }
    heap_caps_free(buf);
    hold(srv.session_fd, -1);
    close(fd);
}

void task(void *)
{
    const bool ready = load_or_make_identity();
    const bool announced = ready && announce();
    const int fd = announced ? listen_on(srv.port) : -1;
    if (!ready || !announced || fd < 0) {
        ESP_LOGE(TAG, "not serving: %s", !ready ? "no identity" : !announced ? "no mDNS" : "no socket");
    } else {
        hold(srv.listen_fd, fd);
        ESP_LOGI(TAG, "%s.local, %s._tcp port %u", srv.hostname, srv.service, static_cast<unsigned>(srv.port));
        if (srv.on_ready != nullptr && !srv.stopping.load()) {
            srv.on_ready(fingerprint);
        }
        while (!srv.stopping.load()) {
            const int client = accept(fd, nullptr, nullptr);
            if (client < 0) {
                if (errno != EAGAIN && errno != EWOULDBLOCK && !srv.stopping.load()) {
                    vTaskDelay(pdMS_TO_TICKS(100)); // a failing accept() is not spun on; its wait for a client ends quietly
                }
                continue;
            }
            if (srv.stopping.load()) {
                close(client); // came in as the server stopped: not served, or its handshake would hold the stop
                break;
            }
            serve(client);
        }
        hold(srv.listen_fd, -1);
        close(fd);
    }
    if (announced) {
        /* Before the service goes, and released before mdns_free(): a set_txt() under way finishes first, and one after
         * is told the service is not there. */
        xSemaphoreTake(srv.txt, portMAX_DELAY);
        srv.announced = false;
        xSemaphoreGive(srv.txt);
        mdns_free();
    }
    wipe(key_pem, sizeof(key_pem)); // loaded from NVS again by the next start()
    wipe(reinterpret_cast<char *>(srv.auth_key), sizeof(srv.auth_key));
    srv.alive.store(false);
    vTaskDelete(nullptr);
}

void copy(char *dst, size_t cap, const char *from)
{
    const size_t n = from != nullptr ? strnlen(from, cap - 1) : 0;
    if (n > 0) {
        std::memcpy(dst, from, n);
    }
    dst[n] = '\0';
}

} // namespace

esp_err_t start(const Config &config)
{
    ESP_RETURN_ON_FALSE(config.nvs_namespace != nullptr && config.hostname != nullptr && config.service != nullptr &&
                            config.auth_key != nullptr,
                        ESP_ERR_INVALID_ARG, TAG, "config");
    if (srv.alive.load()) {
        /* Running, or still ending after a stop(): the caller asks again once running() is false. */
        return srv.stopping.load() ? ESP_ERR_INVALID_STATE : ESP_OK;
    }
    if (srv.fds == nullptr) {
        srv.fds = xSemaphoreCreateMutexStatic(&srv.fds_buf);
    }
    if (srv.txt == nullptr) {
        srv.txt = xSemaphoreCreateMutexStatic(&srv.txt_buf);
    }
    if (srv.full_speed == nullptr && esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "net_server", &srv.full_speed) != ESP_OK) {
        srv.full_speed = nullptr; /* no power management: the CPU runs at full speed anyway */
    }
    copy(srv.nvs_namespace, sizeof(srv.nvs_namespace), config.nvs_namespace);
    copy(srv.hostname, sizeof(srv.hostname), config.hostname);
    copy(srv.service, sizeof(srv.service), config.service);
    copy(srv.txt_key, sizeof(srv.txt_key), config.txt_key);
    copy(srv.txt_value, sizeof(srv.txt_value), config.txt_value);
    srv.port = config.port;
    srv.on_ready = config.on_ready;
    srv.on_line = config.on_line;
    srv.on_session = config.on_session;
    if (srv.out == nullptr) {
        srv.out = xQueueCreate(kOutLines, sizeof(char *));
        ESP_RETURN_ON_FALSE(srv.out != nullptr, ESP_ERR_NO_MEM, TAG, "queue");
    }
    std::memcpy(srv.auth_key, config.auth_key, kAuthKeyBytes);
    srv.stopping.store(false);
    srv.alive.store(true);
    if (xTaskCreate(task, "net_server", kStackBytes, nullptr, kPriority, nullptr) != pdPASS) {
        wipe(reinterpret_cast<char *>(srv.auth_key), sizeof(srv.auth_key));
        srv.alive.store(false);
        ESP_LOGE(TAG, "no memory for the task");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void stop()
{
    if (!srv.alive.load()) {
        return;
    }
    srv.stopping.store(true);
    /* Unblock a session's read; accept() sees the stop within kReadWaitS. The task then closes what it holds, frees mDNS
     * and ends by itself. */
    xSemaphoreTake(srv.fds, portMAX_DELAY);
    if (srv.listen_fd >= 0) {
        shutdown(srv.listen_fd, SHUT_RDWR);
    }
    if (srv.session_fd >= 0) {
        shutdown(srv.session_fd, SHUT_RDWR);
    }
    xSemaphoreGive(srv.fds);
}

bool running() { return srv.alive.load(); }

bool session_up() { return srv.up.load(); }

esp_err_t set_txt(const char *key, const char *value)
{
    if (srv.txt == nullptr || key == nullptr || value == nullptr) {
        return ESP_ERR_INVALID_STATE; /* never started */
    }
    /* Under `txt`: the server's task cannot free mDNS between the check and the call. mDNS announces the changed record
     * itself. */
    xSemaphoreTake(srv.txt, portMAX_DELAY);
    const esp_err_t err =
        srv.announced ? mdns_service_txt_item_set(srv.service, "_tcp", key, value) : ESP_ERR_INVALID_STATE;
    xSemaphoreGive(srv.txt);
    return err;
}

bool write_line(const char *line, size_t len)
{
    if (!srv.up.load() || srv.out == nullptr || len > kMaxLine) {
        return false;
    }
    /* Internal: the line goes out in the clear until TLS encrypts it. */
    char *copy = static_cast<char *>(heap_caps_malloc(len + 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (copy == nullptr) {
        return false;
    }
    std::memcpy(copy, line, len);
    copy[len] = '\n';
    copy[len + 1] = '\0';
    if (xQueueSend(srv.out, &copy, 0) != pdTRUE) {
        heap_caps_free(copy);
        return false;
    }
    return true;
}

}  // namespace net_server
