#include "deck_wifi.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iterator>

#include "deck_link.h"
#include "deck_mock.h"
#include "deck_model.h"
#include "deck_rules.h"
#include "deck_store.h"
#include "devices.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "lvgl.h"
#include "net_server/net_server.h"
#include "nvs.h"
#include "wifi_station/wifi_station.h"

namespace agent_deck::wifi {

namespace {

using model::WifiFailure;
using model::WifiStage;

constexpr const char *kTag = "deck_wifi";

// The radio's events, from the event loop's task to LVGL's.
struct RadioEvent {
    wifi_station::Event event;
    wifi_station::Reason reason;
};

enum class Step : uint8_t {
    kOff,         // the switch off
    kIdle,        // on, nothing joined: the page's not joined, or saved
    kScanning,    // Connect: the deck's scan, for the bridge
    kAsking,      // the scan sent, or a pick: the bridge and the Mac's admin prompt
    kChoosing,    // several networks offered on the page
    kJoining,     // a password in hand: joining
    kConnected,   // joined
    kRejoining,   // a network kept, lost or not yet in reach: asked for again every kRejoinMs
    kError,       // the last Connect failed
};

struct State {
    QueueHandle_t events = nullptr;
    Step step = Step::kOff;
    model::Network saved{};    // name "" for none
    model::Network joining{};  // the network being joined
    char password[wifi_station::kPasswordChars + 1] = {};  // the network being joined's, until it is kept or dropped
    bool keep = false;         // a join from the bridge: kept in NVS once joined; false for the saved network's own
    int tries = 0;
    uint32_t deadline = 0;     // lv_tick_get() by which the bridge must have answered, or the join been given an address
    uint32_t next_ms = 0;      // the next rejoin, or the next refresh
    uint32_t cable_ms = 0;     // the cable's last look
    char host[24] = {};
    wifi_station::Network scan[link::kMaxWifiScan] = {};
    size_t scanned = 0;
    model::Network offered[link::kMaxWifiChoice] = {};
    size_t offered_count = 0;
    bool sntp_on = false;
    bool sntp_china = false;   // the server it asks: China's own, or kTimeServer
    char key[link::kPairKeyChars + 1] = {};  // the pairing's key from the bridge, hex, until the join is kept or dropped
    bool paired = false;       // a pairing's key kept: joined, the deck serves the bridge over Wi-Fi
    bool pairing = false;      // joined with a new key: the page's step 3 until the bridge keeps the pairing
    bool pair_failed = false;  // joined, the bridge silent past kJoinMs: the page's failure held until Retry or Cancel
    bool paired_shown = false; // Bridge paired on the page, held until Done
    bool bridge_shown = false; // the page's Bridge row says Wi-Fi
    uint32_t pairing_until = 0;
    uint32_t serve_ms = 0;     // the server started again no sooner than this, while joined and paired
};

State s;
bool s_ready = false;                  // the driver is up
std::atomic<bool> s_synced{false};     // SNTP set the system clock, on lwIP's task: the RTC follows it on LVGL's
// The server listening, told on its task: its fingerprint, then the flag, for LVGL's task to tell the bridge on the cable.
char s_fingerprint[net_server::kFingerprintChars + 1] = {};
std::atomic<bool> s_server_ready{false};
LineFn s_on_line = nullptr;
SessionFn s_on_session = nullptr;
uint32_t s_use = 0;  // the standby page's Connects with no link up since boot: the service's `use`

bool Due(uint32_t at)
{
    return static_cast<int32_t>(lv_tick_get() - at) >= 0;
}

void Wipe(char *p, size_t n)
{
    volatile char *v = p;
    for (size_t i = 0; i < n; ++i) {
        v[i] = '\0';
    }
}

void PutFact(model::Wifi &w, const char *name, const char *value)
{
    if (w.fact_count < model::kMaxFacts) {
        model::Fact &f = w.facts[w.fact_count++];
        std::snprintf(f.name, sizeof(f.name), "%s", name);
        std::snprintf(f.value, sizeof(f.value), "%s", value);
    }
}

// Whether two records draw the same page: a refresh that changes nothing writes nothing, so no screen rebuilds.
bool Same(const model::Wifi &a, const model::Wifi &b)
{
    if (a.stage != b.stage || a.failure != b.failure || a.failed_step != b.failed_step || a.rejoin != b.rejoin ||
        std::strcmp(a.network.name, b.network.name) != 0 || a.network.locked != b.network.locked || a.network.signal != b.network.signal ||
        a.network_count != b.network_count || a.fact_count != b.fact_count) {
        return false;
    }
    for (size_t i = 0; i < a.network_count; ++i) {
        if (std::strcmp(a.networks[i].name, b.networks[i].name) != 0 || a.networks[i].signal != b.networks[i].signal ||
            a.networks[i].locked != b.networks[i].locked) {
            return false;
        }
    }
    for (size_t i = 0; i < a.fact_count; ++i) {
        if (std::strcmp(a.facts[i].name, b.facts[i].name) != 0 || std::strcmp(a.facts[i].value, b.facts[i].value) != 0) {
            return false;
        }
    }
    return true;
}

// The page: the stage, the network it is about, the networks offered while choosing, and while joined what the network gave.
void Show(WifiStage stage, WifiFailure failure = WifiFailure::kNotInReach, int failed_step = 0, bool rejoin = false)
{
    if (mock::Playing()) {
        return;  // the mock day's radio answers the page
    }
    // Joined, the page's result holds until the hand moves on: a pairing that failed until Retry or Cancel, Bridge paired until Done.
    if (stage == WifiStage::kJoined && s.pair_failed) {
        stage = WifiStage::kFailed;
        failure = WifiFailure::kNotPaired;
        failed_step = 2;
    } else if (stage == WifiStage::kJoined && s.paired_shown) {
        stage = WifiStage::kPaired;
    }
    const model::Wifi &was = model::GetWifi();
    model::Wifi w;
    w.stage = stage;
    w.failure = failure;
    w.failed_step = failed_step;
    w.rejoin = rejoin;
    w.network = stage == WifiStage::kSaved ? s.saved : stage == WifiStage::kNotJoined ? model::Network{} : s.joining;
    if (stage == WifiStage::kChoosing) {
        for (size_t i = 0; i < s.offered_count && i < model::kMaxNetworks; ++i) {
            w.networks[w.network_count++] = s.offered[i];
        }
    }
    wifi_station::Info info{};
    if (stage == WifiStage::kJoined && wifi_station::GetInfo(&info)) {
        w.network.signal = rules::SignalBars(info.rssi);
        PutFact(w, "IP", info.address);
        PutFact(w, "Host", s.host);
        PutFact(w, "Bridge", net_server::session_up() ? "Wi-Fi" : model::LinkUp() ? "Cable" : "None");
        PutFact(w, "Router", info.router);
        PutFact(w, "Subnet", info.subnet);
        PutFact(w, "MAC", info.mac);
    }
    if (!Same(w, was)) {
        model::SetWifi(w);
    }
}

// Not joined: the network kept, or nothing.
void Rest()
{
    Show(s.saved.name[0] != '\0' ? WifiStage::kSaved : WifiStage::kNotJoined);
}

void Fail(WifiFailure failure)
{
    Wipe(s.password, sizeof(s.password));
    Wipe(s.key, sizeof(s.key));
    // The step the page marks failed: the network's while joining — refused, or no address — else the Mac's.
    const bool joining = s.step == Step::kJoining || s.step == Step::kRejoining;
    // The saved network's own join, from the deck alone: its Retry needs no Mac, so no cable.
    const bool rejoin = joining && !s.keep;
    s.step = Step::kError;
    Show(WifiStage::kFailed, failure, joining ? 1 : 0, rejoin);
}

// --- SNTP: the clock set once joined (STICKY_AGENT_DECK §12) -------------------------------------------------------------------------

// On lwIP's task: handed to LVGL's through the flag.
void OnSync(struct timeval *)
{
    s_synced.store(true);
}

void StopSntp()
{
    if (s.sntp_on) {
        esp_netif_sntp_deinit();
        s.sntp_on = false;
    }
}

// Asks the zone's server, and again whenever the zone moves to or from China's: a new server only then.
void StartSntp()
{
    const bool china = model::TimeZone() == rules::kTimeZoneChina;
    if (s.sntp_on && china == s.sntp_china) {
        return;
    }
    StopSntp();
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(china ? rules::kTimeServerChina : rules::kTimeServer);
    config.sync_cb = OnSync;
    const esp_err_t err = esp_netif_sntp_init(&config);
    s.sntp_on = err == ESP_OK;
    s.sntp_china = china;
    if (!s.sntp_on) {
        ESP_LOGW(kTag, "SNTP did not start: %s", esp_err_to_name(err));
    }
}

// The system clock SNTP set, kept in the RTC so the next boot knows the time (STICKY_AGENT_DECK §11).
void KeepSyncedTime()
{
    const time_t now = std::time(nullptr);
    const esp_err_t err = devices::SetUtc(now);
    if (err == ESP_OK) {
        ESP_LOGI(kTag, "time: set by SNTP, %lld UTC, kept in the RTC", static_cast<long long>(now));
    } else {
        ESP_LOGW(kTag, "time: set by SNTP, not kept in the RTC: %s", esp_err_to_name(err));
    }
}

// --- The network kept -------------------------------------------------------------------------------------------------------------------

void LoadSaved()
{
    s.saved = {};
    nvs_handle_t nvs = 0;
    if (nvs_open(store::kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    size_t n = sizeof(s.saved.name);
    if (nvs_get_str(nvs, kNvsName, s.saved.name, &n) != ESP_OK) {
        s.saved.name[0] = '\0';
    }
    size_t pass = 0;  // its length alone, with the terminator: whether the network asks a password
    s.saved.locked = nvs_get_str(nvs, kNvsPassword, nullptr, &pass) == ESP_OK && pass > 1;
    size_t key = 0;
    s.paired = nvs_get_str(nvs, kNvsPairKey, nullptr, &key) == ESP_OK && key == link::kPairKeyChars + 1;
    nvs_close(nvs);
}

// The kept network's password, read when it is joined and wiped once the join is asked for.
void SavedPassword(char *out, size_t cap)
{
    out[0] = '\0';
    nvs_handle_t nvs = 0;
    if (nvs_open(store::kNamespace, NVS_READONLY, &nvs) != ESP_OK) {
        return;
    }
    size_t n = cap;
    if (nvs_get_str(nvs, kNvsPassword, out, &n) != ESP_OK) {
        out[0] = '\0';
    }
    nvs_close(nvs);
}

// The name, the password and the pairing's key erased from NVS, a key never kept counting as erased; false when the flash refused. The
// server's identity stays, so a pairing made again pins the same certificate.
bool EraseSaved()
{
    nvs_handle_t nvs = 0;
    if (nvs_open(store::kNamespace, NVS_READWRITE, &nvs) != ESP_OK) {
        return false;
    }
    bool ok = true;
    for (const char *key : {kNvsName, kNvsPassword, kNvsPairKey}) {
        const esp_err_t err = nvs_erase_key(nvs, key);
        ok = ok && (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND);
    }
    ok = ok && nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    if (ok) {
        s.paired = false;
    }
    return ok;
}

void KeepJoined()
{
    nvs_handle_t nvs = 0;
    bool ok = nvs_open(store::kNamespace, NVS_READWRITE, &nvs) == ESP_OK;
    if (ok) {
        // A join that brought a key pairs the deck; one without leaves a pairing kept before.
        ok = nvs_set_str(nvs, kNvsName, s.joining.name) == ESP_OK && nvs_set_str(nvs, kNvsPassword, s.password) == ESP_OK &&
             (s.key[0] == '\0' || nvs_set_str(nvs, kNvsPairKey, s.key) == ESP_OK) && nvs_commit(nvs) == ESP_OK;
        nvs_close(nvs);
    }
    if (!ok) {
        // Nothing half kept: a name without its password would rejoin with the wrong one. Joined for now, saved nowhere.
        ESP_LOGE(kTag, "the network could not be kept: it is not rejoined, after Disconnect or a restart");
        EraseSaved();
        s.saved = {};
        return;
    }
    s.saved = s.joining;
    s.saved.signal = 0;
    s.paired = s.paired || s.key[0] != '\0';
}

// --- The link over Wi-Fi (STICKY_AGENT_DECK §12.6) -------------------------------------------------------------------------------------------

// On the server's task: the fingerprint, then the flag.
void OnServerReady(const char *fingerprint)
{
    std::snprintf(s_fingerprint, sizeof(s_fingerprint), "%s", fingerprint);
    s_server_ready.store(true);
}

void OnSessionLine(const char *line, size_t len)
{
    if (s_on_line != nullptr) {
        s_on_line(line, len);
    }
}

void OnSessionChange(bool up)
{
    if (s_on_session != nullptr) {
        s_on_session(up);
    }
}

// A paired deck joined serves the bridge over TLS, announced on mDNS. A server still ending after a loss is started again from the tick,
// every kRejoinMs while joined.
void Serve()
{
    s.serve_ms = lv_tick_get() + kRejoinMs;
    if (!s.paired || !net_server::kCanSign || net_server::running()) {
        return;
    }
    // The pairing's key, for the server to check the bridge's answer: read here, copied by start(), wiped.
    char hex[link::kPairKeyChars + 1] = {};
    uint8_t key[net_server::kAuthKeyBytes] = {};
    nvs_handle_t nvs = 0;
    size_t n = sizeof(hex);
    bool have = nvs_open(store::kNamespace, NVS_READONLY, &nvs) == ESP_OK;
    if (have) {
        have = nvs_get_str(nvs, kNvsPairKey, hex, &n) == ESP_OK && std::strlen(hex) == 2 * sizeof(key);
        nvs_close(nvs);
    }
    for (size_t i = 0; have && i < sizeof(key); ++i) {
        unsigned v = 0;
        have = std::sscanf(hex + 2 * i, "%2x", &v) == 1;
        key[i] = static_cast<uint8_t>(v);
    }
    Wipe(hex, sizeof(hex));
    if (!have) {
        Wipe(reinterpret_cast<char *>(key), sizeof(key));
        ESP_LOGE(kTag, "the pairing's key could not be read: the bridge cannot reach the deck over Wi-Fi");
        return;
    }
    char use[12];
    std::snprintf(use, sizeof(use), "%lu", static_cast<unsigned long>(s_use));
    net_server::Config cfg = {};
    cfg.nvs_namespace = store::kNamespace;
    cfg.hostname = s.host;
    cfg.service = kService;
    cfg.port = kPort;
    cfg.on_ready = OnServerReady;
    cfg.auth_key = key;
    cfg.on_line = OnSessionLine;
    cfg.on_session = OnSessionChange;
    cfg.txt_key = kUseTxtKey;
    cfg.txt_value = use;
    const esp_err_t err = net_server::start(cfg);
    Wipe(reinterpret_cast<char *>(key), sizeof(key));
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(kTag, "the TLS server did not start (%s): asked again in %u s", esp_err_to_name(err), static_cast<unsigned>(kRejoinMs / 1000));
    }
}

void StopServing()
{
    net_server::stop();
    s_server_ready.store(false);
    s.pairing = false;
    s.pair_failed = false;
    s.paired_shown = false;
}

// The server listening: where the deck is, to the bridge on the cable, for it to keep with the key and pin the certificate.
void TellPlace()
{
    wifi_station::Info info{};
    if (!wifi_station::GetInfo(&info) || s_fingerprint[0] == '\0') {
        return;
    }
    char host[40];
    std::snprintf(host, sizeof(host), "%s.local", s.host);
    const char *id = s.host + std::strlen("agentdeck-");
    if (!link::WifiStatus({id, host, info.address, kPort, s_fingerprint})) {
        ESP_LOGW(kTag, "wifi_status not sent");
    }
}

void Paired()
{
    s.pairing = false;
    s.pair_failed = false;
    s.paired_shown = true;
    Show(WifiStage::kPaired);
}

// Forget: the name and the password erased. When the erase fails the network stays saved, and the page shows it still there.
void ForgetSaved()
{
    if (EraseSaved()) {
        s.saved = {};
    } else {
        ESP_LOGE(kTag, "the network could not be forgotten: its password is still kept");
    }
}

// --- Joining ------------------------------------------------------------------------------------------------------------------------------

// The scan's word on a network: its bars and whether it asks a password; a name not scanned keeps what it had.
void FromScan(model::Network &n)
{
    for (size_t i = 0; i < s.scanned; ++i) {
        if (std::strcmp(s.scan[i].name, n.name) == 0) {
            n.signal = rules::SignalBars(s.scan[i].rssi);
            n.locked = s.scan[i].secure;
        }
    }
}

void Join(const model::Network &network, const char *password, bool keep)
{
    s.joining = network;
    std::snprintf(s.password, sizeof(s.password), "%s", password);
    s.keep = keep;
    s.tries = 0;
    s.step = Step::kJoining;
    s.deadline = lv_tick_get() + kJoinMs;
    Show(WifiStage::kJoining);
    if (wifi_station::Start() != ESP_OK || wifi_station::Connect(s.joining.name, s.password) != ESP_OK) {
        Fail(WifiFailure::kNotInReach);
    }
}

// The saved network, from the deck alone. Rejoining — the switch on, a restart, the network lost — asks again every kRejoinMs, the deck
// maybe away from it; a Connect pressed ends in an error after kJoinTries.
void JoinSaved(bool rejoining)
{
    char password[wifi_station::kPasswordChars + 1];
    SavedPassword(password, sizeof(password));
    Join(s.saved, password, false);
    Wipe(password, sizeof(password));
    if (rejoining && s.step == Step::kJoining) {
        s.step = Step::kRejoining;
        s.next_ms = lv_tick_get() + kRejoinMs;
    }
}

// Connect with nothing saved: the deck's scan, for the bridge to cross with the Mac's networks. Only with the bridge on the cable — the
// page offers it only then.
void Ask()
{
    if (!link::Up()) {
        return;
    }
    if (wifi_station::Start() != ESP_OK || wifi_station::Scan() != ESP_OK) {
        s.step = Step::kAsking;  // so Fail() marks the Mac's step, not the network's
        Fail(WifiFailure::kNotInReach);
        return;
    }
    s.joining = {};
    s.step = Step::kScanning;
    s.deadline = lv_tick_get() + kAnswerMs;
    Show(WifiStage::kAsking);
}

void Leave()
{
    Wipe(s.password, sizeof(s.password));
    Wipe(s.key, sizeof(s.key));
    StopServing();
    StopSntp();
    wifi_station::CancelScan();
    wifi_station::Disconnect();
}

void SetRadio(bool on)
{
    if (!s_ready) {
        return;
    }
    if (!on) {
        Leave();
        wifi_station::Stop();
        s.step = Step::kOff;
        Rest();
        return;
    }
    if (wifi_station::Start() != ESP_OK) {
        ESP_LOGE(kTag, "the radio did not start");
        s.step = Step::kIdle;
        Rest();
        return;
    }
    if (s.saved.name[0] != '\0') {
        JoinSaved(true);
    } else {
        s.step = Step::kIdle;
        Rest();
    }
}

// --- The radio's events, on LVGL's task ---------------------------------------------------------------------------------------------------

void Scanned()
{
    if (s.step != Step::kScanning) {
        return;
    }
    s.scanned = wifi_station::ScanResults(s.scan, link::kMaxWifiScan);
    if (s.scanned == 0) {
        Fail(WifiFailure::kNotInReach);
        return;
    }
    const char *names[link::kMaxWifiScan];
    int8_t rssi[link::kMaxWifiScan];
    bool secure[link::kMaxWifiScan];
    for (size_t i = 0; i < s.scanned; ++i) {
        names[i] = s.scan[i].name;
        rssi[i] = s.scan[i].rssi;
        secure[i] = s.scan[i].secure;
    }
    if (!link::WifiJoin(names, rssi, secure, s.scanned)) {
        Fail(WifiFailure::kNoAnswer);
        return;
    }
    s.step = Step::kAsking;
    s.deadline = lv_tick_get() + kAnswerMs;
}

void Connected()
{
    if (s.step != Step::kJoining && s.step != Step::kRejoining) {
        return;
    }
    // A join that brought a key pairs the deck: the page shows step 3 until the bridge says it kept the pairing (wifi_paired), or a
    // session over Wi-Fi answers the challenge, or kJoinMs passes, when the page's failure offers Retry, the deck still joined.
    s.pairing = s.keep && s.key[0] != '\0';
    if (s.keep) {
        KeepJoined();
    }
    Wipe(s.password, sizeof(s.password));
    Wipe(s.key, sizeof(s.key));
    s.step = Step::kConnected;
    s.next_ms = lv_tick_get() + kRefreshMs;
    s.pairing_until = lv_tick_get() + kJoinMs;
    StartSntp();
    ESP_LOGI(kTag, "joined; internal RAM free %u B, largest block %u B", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
    Serve();
    Show(s.pairing ? WifiStage::kPairing : WifiStage::kJoined);
}

void Disconnected(wifi_station::Reason reason)
{
    switch (s.step) {
    case Step::kJoining:
        if (reason == wifi_station::Reason::kLeft) {
            break;  // left on purpose before a join: not a try
        }
        if (reason == wifi_station::Reason::kAuthFailed) {
            Fail(WifiFailure::kWrongPassword);
        } else if (++s.tries >= kJoinTries) {
            Fail(reason == wifi_station::Reason::kHandshake ? WifiFailure::kWrongPassword : WifiFailure::kNotInReach);
        } else if (wifi_station::Retry() != ESP_OK) {
            Fail(WifiFailure::kNotInReach);
        }
        break;
    case Step::kConnected:
        StopSntp();
        StopServing();
        if (s.saved.name[0] == '\0') {  // a network the flash would not keep: nothing to ask for again
            s.step = Step::kIdle;
            Rest();
            break;
        }
        // Lost: asked for again while the switch is on.
        s.joining = s.saved;
        s.step = Step::kRejoining;
        s.next_ms = lv_tick_get() + kRejoinMs;
        Show(WifiStage::kJoining);
        break;
    case Step::kRejoining:
        s.next_ms = lv_tick_get() + kRejoinMs;
        break;
    default:
        break;  // left on purpose: Disconnect, Forget, Cancel or the switch
    }
}

// On the event loop's task: handed on, nothing else.
void OnRadio(wifi_station::Event event, wifi_station::Reason reason)
{
    const RadioEvent e{event, reason};
    if (s.events != nullptr && xQueueSend(s.events, &e, 0) != pdTRUE) {
        ESP_LOGW(kTag, "a radio event dropped: the queue is full");
    }
}

void AnswerAsks();

void OnTick(lv_timer_t *)
{
    AnswerAsks();
    RadioEvent e{};
    while (s.events != nullptr && xQueueReceive(s.events, &e, 0) == pdTRUE) {
        switch (e.event) {
        case wifi_station::Event::kScanDone: Scanned(); break;
        case wifi_station::Event::kConnected: Connected(); break;
        case wifi_station::Event::kDisconnected: Disconnected(e.reason); break;
        }
    }
    if (Due(s.cable_ms)) {
        s.cable_ms = lv_tick_get() + kCableLookMs;
        model::SetCablePlugged(devices::UsbPresent());
    }
    if (s_synced.exchange(false)) {
        KeepSyncedTime();
    }
    if (s.step == Step::kConnected && s.sntp_on && (model::TimeZone() == rules::kTimeZoneChina) != s.sntp_china) {
        StartSntp();  // the zone moved to or from China's: its server with it
    }
    if (s_server_ready.exchange(false) && s.step == Step::kConnected) {
        TellPlace();
    }
    if (s.step == Step::kConnected && s.pairing && Due(s.pairing_until)) {
        s.pairing = false;
        s.pair_failed = true;
        ESP_LOGW(kTag, "the bridge did not say it kept the pairing: the deck joined, the pairing failed");
        Show(WifiStage::kJoined);  // held as the pairing's failure
    }
    // A session over Wi-Fi, its challenge answered with the key, proves the pairing: an older bridge never says wifi_paired.
    if (s.step == Step::kConnected && (s.pairing || s.pair_failed) && net_server::session_up()) {
        Paired();
    }
    // The page's Bridge row follows the session over Wi-Fi as it comes and goes.
    if (s.step == Step::kConnected && net_server::session_up() != s.bridge_shown) {
        s.bridge_shown = net_server::session_up();
        if (!s.pairing) {
            Show(WifiStage::kJoined);
        }
    }
    if (s.step == Step::kConnected && s.paired && !net_server::running() && Due(s.serve_ms)) {
        Serve();
    }
    if (s.step == Step::kScanning || s.step == Step::kAsking) {
        if (!link::Up() || Due(s.deadline)) {
            Fail(WifiFailure::kNoAnswer);  // the bridge gone from the cable, or the Mac silent
        }
    } else if (s.step == Step::kJoining && Due(s.deadline)) {
        wifi_station::Disconnect();
        Fail(WifiFailure::kNotInReach);
    } else if (s.step == Step::kRejoining && Due(s.next_ms)) {
        JoinSaved(true);
    } else if (s.step == Step::kConnected && !s.pairing && Due(s.next_ms)) {
        s.next_ms = lv_tick_get() + kRefreshMs;
        Show(WifiStage::kJoined);  // the signal now, and whether the bridge is on the cable; nothing written when nothing changed
    }
}

// --- The bridge's answers and the page's asks, on LVGL's task -----------------------------------------------------------------------------

WifiFailure FailureOf(const char *reason)
{
    return std::strcmp(reason, "cancelled") == 0     ? WifiFailure::kPromptCancelled
           : std::strcmp(reason, "no_password") == 0 ? WifiFailure::kNoPassword
                                                     : WifiFailure::kNotInReach;
}

void OnBridge(const link::WifiReply &r)
{
    if (mock::Playing()) {
        return;
    }
    if (r.kind == link::WifiReply::Kind::kPaired) {
        if (s.step == Step::kConnected && (s.pairing || s.pair_failed)) {
            Paired();  // a late word still pairs: the bridge kept it after all
        }
        return;
    }
    if (s.step != Step::kAsking) {
        return;  // cancelled, or not asked: a late answer is dropped
    }
    switch (r.kind) {
    case link::WifiReply::Kind::kChoose: {
        s.offered_count = std::min(r.count, link::kMaxWifiChoice);
        for (size_t i = 0; i < s.offered_count; ++i) {
            s.offered[i] = {};
            std::snprintf(s.offered[i].name, sizeof(s.offered[i].name), "%s", r.names[i]);
            s.offered[i].signal = rules::SignalBars(r.rssi[i]);
            s.offered[i].locked = true;
            FromScan(s.offered[i]);
        }
        if (s.offered_count == 0) {
            Fail(WifiFailure::kNotInReach);
            return;
        }
        // Strongest first, whatever order the bridge sent them in.
        std::stable_sort(s.offered, s.offered + s.offered_count,
                         [](const model::Network &a, const model::Network &b) { return a.signal > b.signal; });
        s.step = Step::kChoosing;
        Show(WifiStage::kChoosing);
        break;
    }
    case link::WifiReply::Kind::kJoin: {
        model::Network n{};
        std::snprintf(n.name, sizeof(n.name), "%s", r.name);
        n.locked = r.password[0] != '\0';
        n.signal = 0;
        FromScan(n);
        std::snprintf(s.key, sizeof(s.key), "%s", r.key);  // "" from a bridge before pairing: the join pairs nothing
        Join(n, r.password, true);
        break;
    }
    case link::WifiReply::Kind::kError:
        Fail(FailureOf(r.reason));
        break;
    case link::WifiReply::Kind::kPaired:
        break;
    }
}

// The pairing again, the deck still joined: the bridge on the cable told where once more, and its word waited for kJoinMs — the Mac not
// asked. The page offers it only with the bridge there.
void RetryPairing()
{
    s.pair_failed = false;
    s.pairing = true;
    s.pairing_until = lv_tick_get() + kJoinMs;
    if (net_server::running() && s_fingerprint[0] != '\0') {
        TellPlace();
    }
    Show(WifiStage::kPairing);
}

void Answer(model::WifiAsk ask, int arg)
{
    if (!s_ready) {
        return;
    }
    switch (ask) {
    case model::WifiAsk::kConnect:
    case model::WifiAsk::kRetry:
        if (ask == model::WifiAsk::kRetry && s.step == Step::kConnected && s.pair_failed) {
            RetryPairing();
            break;
        }
        // A saved network is rejoined from the deck alone; with none, the Mac is asked.
        if (s.saved.name[0] != '\0') {
            JoinSaved(false);
        } else {
            Ask();
        }
        break;
    case model::WifiAsk::kScan:
        Ask();
        break;
    case model::WifiAsk::kPick:
        if (s.step != Step::kChoosing || arg < 0 || static_cast<size_t>(arg) >= s.offered_count) {
            return;
        }
        if (!link::WifiPick(s.offered[arg].name)) {
            Fail(WifiFailure::kNoAnswer);
            return;
        }
        s.joining = s.offered[arg];
        s.step = Step::kAsking;
        s.deadline = lv_tick_get() + kAnswerMs;
        Show(WifiStage::kAsking);
        break;
    case model::WifiAsk::kCancel:
    case model::WifiAsk::kDisconnect:
        Leave();
        s.step = Step::kIdle;
        Rest();
        break;
    case model::WifiAsk::kForget:
        Leave();
        ForgetSaved();
        s.step = Step::kIdle;
        Rest();
        break;
    case model::WifiAsk::kDone:
        s.paired_shown = false;
        if (s.step == Step::kConnected) {
            Show(WifiStage::kJoined);
        }
        break;
    case model::WifiAsk::kSwitch:
        SetRadio(arg != 0);
        break;
    }
}

// The page's asks, heard now and answered on the tick: an answer rebuilds the page, and inside the click that asked it would delete the
// very button whose handler is still running (STICKY_AGENT_DECK §8.1). As the mock answers, a tick later.
struct Asked {
    model::WifiAsk ask;
    int arg;
};
Asked s_asked[4] = {};
size_t s_asked_count = 0;

void OnAsk(model::WifiAsk ask, int arg)
{
    if (s_asked_count < std::size(s_asked)) {
        s_asked[s_asked_count++] = {ask, arg};
    } else {
        ESP_LOGW(kTag, "a Wi-Fi ask dropped: four already wait");
    }
}

void AnswerAsks()
{
    const size_t count = s_asked_count;
    Asked asked[std::size(s_asked)];
    std::copy(s_asked, s_asked + count, asked);
    s_asked_count = 0;
    for (size_t i = 0; i < count; ++i) {
        Answer(asked[i].ask, asked[i].arg);
    }
}

}  // namespace

bool Prepare(const char *id)
{
    s = {};
    s.events = xQueueCreate(8, sizeof(RadioEvent));
    std::snprintf(s.host, sizeof(s.host), "agentdeck-%s", id);
    LoadSaved();
    const esp_err_t err = s.events != nullptr ? wifi_station::Init(s.host, OnRadio) : ESP_ERR_NO_MEM;
    s_ready = err == ESP_OK;
    if (!s_ready) {
        ESP_LOGE(kTag, "no radio (%s): the Wi-Fi page stays not joined", esp_err_to_name(err));
        return false;
    }
    if (model::WifiOn() && wifi_station::Start() != ESP_OK) {
        ESP_LOGE(kTag, "the radio did not start");
    }
    ESP_LOGI(kTag, "radio %s, a network %s; internal RAM free %u B, largest block %u B", model::WifiOn() ? "on" : "off",
             s.saved.name[0] != '\0' ? "kept" : "not kept", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
    return true;
}

void SetSession(LineFn on_line, SessionFn on_session)
{
    s_on_line = on_line;
    s_on_session = on_session;
}

bool WantsLvgl()
{
    return s.events != nullptr && uxQueueMessagesWaiting(s.events) > 0;
}

bool RaiseUse()
{
    ++s_use;
    char use[12];
    std::snprintf(use, sizeof(use), "%lu", static_cast<unsigned long>(s_use));
    return net_server::set_txt(kUseTxtKey, use) == ESP_OK;
}

void Start()
{
    model::SetCablePlugged(devices::UsbPresent());
    if (lv_timer_create(OnTick, kTickMs, nullptr) == nullptr) {
        ESP_LOGE(kTag, "no timer for the radio: the Wi-Fi page stays as it is");
        return;
    }
    model::SetWifiListener(OnAsk);
    link::SetWifiListener(OnBridge);
    if (s_ready) {
        SetRadio(model::WifiOn());
    } else {
        Rest();
    }
}

}  // namespace agent_deck::wifi
