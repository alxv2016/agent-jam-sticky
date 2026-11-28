#pragma once

/*
 * THE DECK ON THE NETWORK (STICKY_AGENT_DECK §12.7): its TLS identity, its name on mDNS and a TLS server for the
 * bridge. Generic — no board, no app: the agent deck's feature starts it once the station has an address and stops it
 * when the network goes. Ported from the agent deck's net_server, unchanged but for its names.
 *
 * The identity is an ECDSA P-256 key and a self-signed certificate, made once on the chip and kept in NVS (the
 * namespace the caller names), so the fingerprint the bridge pins stays the same across restarts. The server runs on
 * its own task: it makes or loads the identity, announces `<hostname>.local` and the service, then takes one session at
 * a time. NVS must be initialised, and the station up, before start().
 *
 * A SESSION (STICKY_AGENT_DECK §12.7): the TLS handshake, then the deck's challenge — `agentdeck-challenge <nonce>`,
 * 32 random bytes in hex — which the client answers within kAuthMs with `agentdeck-answer <HMAC-SHA256 of the nonce
 * under the pairing's key>`, and the deck says `agentdeck-ok`. Only then do the session's lines reach on_line(), and
 * write_line() sends; a wrong or late answer closes the session. The server's task owns the session: it reads, and
 * writes the lines other tasks queue between reads.
 */

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "sdkconfig.h"

namespace net_server {

/* Whether this build can make the identity: its certificate is signed by mbedTLS's certificate writer,
 * CONFIG_MBEDTLS_X509_CREATE_C, which a board on Wi-Fi sets in its own sdkconfig.defaults (STICKY_AGENT_DECK §12.7).
 * Without it the server still compiles, for a board that requires it and never starts it, and a start() makes no
 * identity and serves nothing; a caller that serves checks this at compile time. */
#if CONFIG_MBEDTLS_X509_CREATE_C
inline constexpr bool kCanSign = true;
#else
inline constexpr bool kCanSign = false;
#endif

/* The certificate's SHA-256, hex, as the bridge pins it. */
inline constexpr size_t kFingerprintChars = 64;
/* The pairing's shared key, which the client's answer proves it holds. */
inline constexpr size_t kAuthKeyBytes = 32;
/* A session's line, its line end not counted, is under this: kMaxLine - 1 characters at most, as the cable's; a
 * longer one is dropped whole. 50 KB, as deck_link::kMaxLine: a 16 KB request body escaped. */
inline constexpr size_t kMaxLine = 50 * 1024;
/* How long the client has to answer the challenge, the handshake done. */
inline constexpr uint32_t kAuthMs = 5000;

/* Told on the server's task once the identity is ready and the server listens: what the caller passes on — never touch
 * LVGL here. */
using ReadyFn = void (*)(const char *fingerprint);
/* A line of an authenticated session, without its line end, NUL-terminated; on the server's task. */
using LineFn = void (*)(const char *line, size_t len);
/* An authenticated session up, or over; on the server's task. */
using SessionFn = void (*)(bool up);

struct Config {
    const char *nvs_namespace; // where the identity is kept
    const char *hostname;      // announced as <hostname>.local
    const char *service;       // the mDNS service type, "_agentdeck"
    uint16_t port;
    ReadyFn on_ready;
    const uint8_t *auth_key; // kAuthKeyBytes, copied; the server wipes its copy as it ends
    LineFn on_line;
    SessionFn on_session;
    /* One TXT item the service is announced with, both copied; nullptr key for none. set_txt() changes its value. */
    const char *txt_key;
    const char *txt_value;
};

/* The server on its task, if it is not already running; the strings are copied. ESP_ERR_INVALID_STATE while a stop()
 * is still ending it: ask again once running() is false. */
esp_err_t start(const Config &config);
/* The server told to stop and its sockets shut; it closes them, ends its announcement and its task by itself, within
 * about a second: its waits look at the stop that often. Returns at once; nothing if it is not running. */
void stop();
/* Whether its task is alive: serving, or ending after a stop(). */
bool running();
/* Whether an authenticated session is up. */
bool session_up();
/* The service's TXT item `key` set to `value` and announced again, from any task; ESP_ERR_INVALID_STATE while the
 * service is not announced — the server not running, or ending. The agent deck's `use=<n>` (STICKY_AGENT_DECK §12.7). */
esp_err_t set_txt(const char *key, const char *value);
/* One line to the client, its line end added: queued for the server's task, from any task. False with no
 * authenticated session, a line over kMaxLine or the queue full — dropped. */
bool write_line(const char *line, size_t len);

}  // namespace net_server
