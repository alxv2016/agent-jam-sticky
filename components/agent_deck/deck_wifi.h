// The Wi-Fi page on the real radio (STICKY_AGENT_DECK §12): the page's asks (model::AskWifi), the bridge's Wi-Fi records on the cable
// (link::WifiJoin and its answers) and the station driver (wifi_station), tied together on LVGL's task, the result written to the model's
// Wi-Fi record; the network the bridge gave kept in NVS and rejoined; the clock set by SNTP once joined. Ported from the agent deck's
// wifi_join, without the pairing, which comes with the link over Wi-Fi. While the mock day plays, its own radio answers the page.
//
// The network's password is kept in NVS unencrypted, as the original deck keeps it — the person's choice, 2026-11-27: encrypting NVS
// needs an eFuse key burned for good. Nothing here logs a network's name or its password.

#pragma once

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

// NVS keys, in the settings' namespace (deck_store.h): the network kept and its password.
inline constexpr const char *kNvsName = "wifi_name";
inline constexpr const char *kNvsPassword = "wifi_pass";  // secret-exception: the NVS key's name, not a secret

// Once at kReady, NVS ready, before the LVGL lock: the driver, with `id` (the hello's) making the host name agentdeck-<id>; the network
// kept; the radio on if the settings' switch is — its start calibrates for a moment. False with no radio: the page stays not joined.
bool Prepare(const char *id);
// Then under the LVGL lock: the page's and the bridge's listeners, the tick, and the network kept rejoined if the switch is on.
void Start();

}  // namespace agent_deck::wifi
