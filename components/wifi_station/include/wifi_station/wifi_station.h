// The radio as a Wi-Fi station on 2.4 GHz (STICKY_HARDWARE_SPECS §1): a scan in the background, one network joined and left, and
// what the network gave it. Generic — no board, no screen: the agent deck's Wi-Fi drives it (STICKY_AGENT_DECK §12). Its events
// come on the default event loop's task: a caller hands them to its own task, the LVGL one among them, and never touches LVGL
// there. Ported from the agent deck's wifi_station.
//
// NVS must be initialised before Init() (the radio keeps its calibration there); the network's password is the caller's to keep —
// the driver holds none past a Connect() and stores nothing (WIFI_STORAGE_RAM). Nothing here logs a network's name: the Wi-Fi
// library's own log, which names the network it joins at INFO, is held to warnings.

#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"

namespace wifi_station {

inline constexpr size_t kNameChars = 32;  // an SSID's most
inline constexpr size_t kPasswordChars = 64;

struct Network {
    char name[kNameChars + 1];
    int8_t rssi;  // dBm
    bool secure;  // asks for a password
};

// What the network gave the deck, and how it hears it.
struct Info {
    char address[16];
    char router[16];
    char subnet[16];
    char mac[18];
    int8_t rssi;
};

enum class Event : uint8_t {
    kScanDone,      // ScanResults() holds the scan
    kConnected,     // joined and given an address: GetInfo() holds it
    kDisconnected,  // left, refused or lost: the Reason says which
};

enum class Reason : uint8_t {
    kNone,
    kNotFound,    // no network of that name in reach
    kAuthFailed,  // the network refused the password outright
    kHandshake,   // the key handshake timed out: a wrong password, or a weak signal
    kLeft,        // the deck left on purpose: Disconnect(), Stop()
    kOther,       // a beacon lost, the network gone
};

// On the default event loop's task: keep it short, and hand it on.
using EventFn = void (*)(Event event, Reason reason);

// Once: netif, the default event loop, the radio in station mode, its events to `on_event`. The radio stays off.
esp_err_t Init(const char *hostname, EventFn on_event);
// The radio on and off; off leaves any network.
esp_err_t Start();
esp_err_t Stop();
bool Started();
// A scan of every channel, kScanDone when it ends.
esp_err_t Scan();
// The last scan's networks, one each by name — the strongest of a name — strongest first, names that are no plain printable ASCII
// left out; how many were written.
size_t ScanResults(Network *out, size_t cap);
// Joins `name` with `password` ("" for an open network); kConnected or kDisconnected follows.
esp_err_t Connect(const char *name, const char *password);
// The last Connect() asked again, after a kDisconnected: nothing left first, so no kLeft follows.
esp_err_t Retry();
// A scan running stopped: its results dropped.
void CancelScan();
// Leaves the network; kDisconnected follows.
esp_err_t Disconnect();
// While joined: the network's addresses, the deck's MAC and the signal now. False while not.
bool GetInfo(Info *out);

}  // namespace wifi_station
