// The Wi-Fi page on the real radio (STICKY_AGENT_DECK §12): the page's asks (model::AskWifi), the bridge's Wi-Fi records on the cable
// (link::WifiJoin and its answers) and the station driver (wifi_station), tied together on LVGL's task, the result written to the model's
// Wi-Fi record; the network the bridge gave kept in NVS and rejoined; the clock set by SNTP once joined. Ported from the agent deck's
// wifi_join. While the mock day plays, its own radio answers the page.
//
// THE PAIRING AND THE LINK OVER WI-FI (STICKY_AGENT_DECK §12.6, §12.7): a join the bridge gave on the cable brings the pairing's key, kept with
// the network. Joined and paired, the deck serves the bridge over TLS on the network (net_server) and is found by mDNS; the bridge is
// told where on the cable (link::WifiStatus), and the page shows step 3 until the bridge says it kept the pairing, or a session over
// Wi-Fi answers the challenge with the key. The session's lines go to the listener SetSession names.
//
// The network's password and the pairing's key are kept in NVS unencrypted, as the original deck keeps them — the person's choice,
// 2026-11-27: encrypting NVS needs an eFuse key burned for good. Nothing here logs a network's name, its password or the key.

#pragma once

#include <cstddef>
#include <cstdint>

namespace agent_deck::wifi {

// How often the radio's events and the deadlines are looked at, on LVGL's task.
inline constexpr uint32_t kTickMs = 100;
// How long Connect waits for the bridge: the person types an admin password into the Mac's prompt.
inline constexpr uint32_t kAnswerMs = 150 * 1000;
// Joins in a row that fail before an error: not in reach, or a wrong password when the key handshake timed out each time — a weak
// signal times it out too, so one is not enough. A password refused outright is a wrong password at once.
inline constexpr int kJoinTries = 3;
// How long a join may take to be given an address: a network that takes the deck and gives none is not in reach.
inline constexpr uint32_t kJoinMs = 20 * 1000;
// A network kept is asked for again this often — the switch on, a restart, the network lost — the deck maybe away from it.
inline constexpr uint32_t kRejoinMs = 5 * 1000;
// The joined network's signal and addresses read again this often, for the Wi-Fi page.
inline constexpr uint32_t kRefreshMs = 5 * 1000;
// How often the cable is looked at, for the Wi-Fi page's words when the bridge is not heard: no cable, or no bridge on the Mac.
inline constexpr uint32_t kCableLookMs = 1000;

// NVS keys, in the settings' namespace (deck_store.h): the network kept, its password and the pairing's key. The server keeps its own
// identity there too, `tls_key` and `tls_cert` (net_server).
inline constexpr const char *kNvsName = "wifi_name";
inline constexpr const char *kNvsPassword = "wifi_pass";  // secret-exception: the NVS key's name, not a secret
inline constexpr const char *kNvsPairKey = "pair_key";    // secret-exception: the NVS key's name, not a secret

// Where the deck serves the bridge, as the bridge expects it: the port, kept with the pairing; the mDNS service, `_agentdeck._tcp`; and
// the TXT item the standby page's Connect raises with no link up, `use=<n>`, which the bridge's browse watches (STICKY_AGENT_DECK §12.7).
inline constexpr uint16_t kPort = 8443;
inline constexpr const char *kService = "_agentdeck";
inline constexpr const char *kUseTxtKey = "use";

// A session's line, without its line end, on the server's task; and a session up or over, on the same task. Neither may touch LVGL.
using LineFn = void (*)(const char *line, size_t len);
using SessionFn = void (*)(bool up);

// Once at kReady, NVS ready, before the LVGL lock: the driver, with `id` (the hello's) making the host name agentdeck-<id>; the network
// kept; the radio on if the settings' switch is — its start calibrates for a moment. False with no radio: the page stays not joined.
bool Prepare(const char *id);
// Then under the LVGL lock: the page's and the bridge's listeners, the tick, and the network kept rejoined if the switch is on.
void Start();
// Before Start: where an authenticated session's lines and its coming and going go.
void SetSession(LineFn on_line, SessionFn on_session);
// The standby page's Connect with no link up: the service's `use` raised and announced, so the bridge's browse sees the deck asking.
// False while the deck is not serving.
bool RaiseUse();
// Whether the radio has news for LVGL's task — an event queued, a network lost or joined — from any task: the sleeping deck's
// watcher wakes LVGL for it (STICKY_AGENT_DECK §13).
bool WantsLvgl();

}  // namespace agent_deck::wifi
