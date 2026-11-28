// The agent deck's side of the link to the bridge on the Mac (STICKY_AGENT_DECK §10): the bridge's records into the model, the person's
// answers out, as lines on the USB cable. LVGL only, so the host tests build it, and every call runs on LVGL's task under its lock. Ported
// from the agent deck's deck_link, its protocol unchanged — the bridge's own design doc, in its sections on the link, is its home.
//
// A line is kPrefix, the CRC-32 of the JSON in eight hex digits, a space, then one JSON object:
//
//     @deck 497c309c {"type":"ping"}
//
// In, from the bridge: "agent", "remove", "usage", "request", "question", "close" with the model's fields and limits; "reset" (the
// snapshot's first line: everything forgotten and sent again, the deck off standby); "standby" (another deck is the active one); "ping"
// (every kPingMs); "ack" (an answer reached it, with a question's "part"); "hello" (the bridge opened the port: say hello). Out, from
// the deck: "hello" (the deck started, lost the bridge or was asked), "decision" and "answer" (each sent again every kResendMs until
// its "ack", kMaxSends times at most) and "use" (the standby page's Connect, sent once). The Wi-Fi records are below.

#pragma once

#include <cstddef>
#include <cstdint>

namespace agent_deck::link {

inline constexpr const char *kPrefix = "@deck ";
// How often the bridge pings, and how long the deck waits past that before it takes the bridge for gone: four pings, since the longest
// line takes about 4.4 s on the cable at 115200 baud.
inline constexpr uint32_t kPingMs = 2000;
inline constexpr uint32_t kLostMs = 4 * kPingMs;
inline constexpr uint32_t kResendMs = 1000;
inline constexpr int kMaxSends = 10;
// A decision, an answer or a hello, built on LVGL's stack.
inline constexpr size_t kMaxShortOut = 160;

// Writes one line to the cable; false when it could not.
using SendFn = bool (*)(const char *line, size_t len);

// THE HELLO: version 5 — 2 takes "question", 3 the state "idle" and `active`, 4 names the deck (`id`, `board`, `link`), 5 takes
// "standby" and sends "use". Each field is 1 to kMaxHelloField characters of a–z, 0–9 and '-'. `body` is the longest request body the
// deck takes, model::kBodyBytes, and `name` the longest agent's name, model::kNameChars, which the bridge sends whole up to there.
inline constexpr int kHelloVersion = 5;
inline constexpr size_t kMaxHelloField = 16;
struct Hello {
    const char *id;     // the deck's own: its Wi-Fi MAC's last two bytes in hex
    const char *board;  // "sticky"
    const char *link;   // "usb" on the cable
};

// Once, under the LVGL lock: where lines go, who the deck is, and the timer that keeps the link's time; sends a hello. False when a
// field of `hello` breaks its rule, or with no timer to give.
bool Init(SendFn send, const Hello &hello);

// A line that came in, after kPrefix. False when its CRC or JSON is wrong, its JSON nests deeper than two levels, or it is not a
// record the deck knows: the line is dropped and nothing changes. A good line keeps the link up.
bool Take(const char *line, size_t len);

// The person's answer to request `id`, sent now and again until the bridge acknowledges it.
void Decided(uint32_t id, bool allow);
// The person's answer to part `part` of question `id`, bit n for option n, 0 to leave it to the terminal; sent the same way.
void Answered(uint32_t id, uint8_t part, uint8_t chosen);
// The standby page's Connect: "make me the active deck", sent once. False when the line could not be written.
bool Use();

// Whether the bridge has been heard within kLostMs.
bool Up();
// The link the hello names from now on: "usb" or "wifi", as the line it answers came (STICKY_AGENT_DECK §12.7). False when it breaks the
// hello's field rule, or before Init.
bool SetLink(const char *link);

// THE WI-FI RECORDS (STICKY_AGENT_DECK §12): the deck asks the bridge, on the cable, for the network the Mac is on. Out: "wifi_join"
// (the deck's scan: names, signals, whether each asks a password), "wifi_pick" (the network picked on the page) and "wifi_status" (where
// the deck serves, below). In, to the
// listener: "wifi_choose" (several networks both know), "wifi" (the network, its password and the pairing's shared key),
// "wifi_paired" (the bridge kept the pairing) and "wifi_error" (why not). The password and the key are held only as long as the
// listener's call, and wiped as it returns; nothing here logs a record.
inline constexpr size_t kMaxWifiScan = 10;
inline constexpr size_t kMaxWifiChoice = 4;
inline constexpr size_t kWifiNameChars = 32;
inline constexpr size_t kWifiPasswordChars = 64;
inline constexpr size_t kPairKeyChars = 64;  // the pairing's shared key: 32 random bytes from the bridge, in hex
struct WifiReply {
    enum class Kind : uint8_t { kChoose, kJoin, kPaired, kError } kind;
    size_t count;                                    // kChoose: how many names
    char names[kMaxWifiChoice][kWifiNameChars + 1];  // kChoose, the bridge's order
    int8_t rssi[kMaxWifiChoice];                     // kChoose
    char name[kWifiNameChars + 1];                   // kJoin
    char password[kWifiPasswordChars + 1];           // kJoin; "" for an open network
    char key[kPairKeyChars + 1];                     // kJoin: the shared key, hex; "" from a bridge before pairing
    char reason[16];                                 // kError: "not_in_reach", "cancelled", "no_password"
};
using WifiFn = void (*)(const WifiReply &reply);
// Where the bridge's Wi-Fi records go, on LVGL's task; nullptr drops them.
void SetWifiListener(WifiFn listener);
// The deck's scan, sent once: up to kMaxWifiScan networks. False when it could not be sent.
bool WifiJoin(const char *const *names, const int8_t *rssi, const bool *secure, size_t count);
// The network picked from a wifi_choose. False when it could not be sent.
bool WifiPick(const char *name);
// "wifi_status": where the deck serves the bridge over Wi-Fi, for it to keep with the pairing's key and pin the certificate — sent on
// the cable as the server listens, and again on a pairing's Retry (STICKY_AGENT_DECK §12.6). False when it could not be sent.
struct WifiPlace {
    const char *id;           // the hello's
    const char *host;         // "agentdeck-<id>.local"
    const char *address;      // the station's IPv4
    uint16_t port;
    const char *fingerprint;  // the certificate's SHA-256, 64 hex digits
};
bool WifiStatus(const WifiPlace &place);

// The CRC-32 the line carries (IEEE 802.3, as Python's zlib.crc32).
uint32_t Crc32(const char *data, size_t len);
// `json` as a line, kPrefix and CRC before it; its length, or 0 when it does not fit `cap`.
size_t Encode(char *out, size_t cap, const char *json);

}  // namespace agent_deck::link
