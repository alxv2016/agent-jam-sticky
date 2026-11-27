// The host tests' radio: wifi_station's interface (components/wifi_station) over an in-memory station a test drives — what Start, Scan,
// Connect and Disconnect were asked, the scan and the network's facts to give, and FakeRadio() to send an event as the event loop would.
#pragma once
#include <string>

#include "wifi_station/wifi_station.h"

struct FakeStation {
    wifi_station::EventFn listener = nullptr;
    std::string hostname;
    bool started = false;
    int starts = 0;
    int stops = 0;
    int scans = 0;
    int connects = 0;
    int retries = 0;
    int disconnects = 0;
    int cancels = 0;
    std::string name;      // the last Connect's
    std::string password;  // the last Connect's
    wifi_station::Network results[12] = {};
    size_t result_count = 0;
    bool joined = false;  // GetInfo answers
    wifi_station::Info info = {"192.168.1.42", "192.168.1.1", "255.255.255.0", "02:3F:2A:00:00:42", -55};
    esp_err_t init_error = ESP_OK;
};
inline FakeStation g_fake_station;

// An event from the radio, as the event loop's task hands it on.
inline void FakeRadio(wifi_station::Event event, wifi_station::Reason reason = wifi_station::Reason::kNone)
{
    if (event == wifi_station::Event::kConnected) {
        g_fake_station.joined = true;
    } else if (event == wifi_station::Event::kDisconnected) {
        g_fake_station.joined = false;
    }
    if (g_fake_station.listener != nullptr) {
        g_fake_station.listener(event, reason);
    }
}
