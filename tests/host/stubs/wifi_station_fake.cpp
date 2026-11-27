// The host tests' radio: wifi_station's functions over g_fake_station (wifi_station_fake.h). A test lists this file on its
// `// host-sources:` line in place of components/wifi_station.
#include "wifi_station_fake.h"

#include <cstdio>

namespace wifi_station {

esp_err_t Init(const char *hostname, EventFn on_event)
{
    g_fake_station.listener = on_event;
    g_fake_station.hostname = hostname != nullptr ? hostname : "";
    return g_fake_station.init_error;
}
esp_err_t Start()
{
    if (!g_fake_station.started) {
        g_fake_station.started = true;
        ++g_fake_station.starts;
    }
    return ESP_OK;
}
esp_err_t Stop()
{
    if (g_fake_station.started) {
        g_fake_station.started = false;
        ++g_fake_station.stops;
    }
    return ESP_OK;
}
bool Started() { return g_fake_station.started; }
esp_err_t Scan()
{
    if (!g_fake_station.started) {
        return ESP_ERR_INVALID_STATE;
    }
    ++g_fake_station.scans;
    return ESP_OK;
}
size_t ScanResults(Network *out, size_t cap)
{
    size_t n = 0;
    for (; n < g_fake_station.result_count && n < cap; ++n) {
        out[n] = g_fake_station.results[n];
    }
    return n;
}
esp_err_t Connect(const char *name, const char *password)
{
    if (!g_fake_station.started) {
        return ESP_ERR_INVALID_STATE;
    }
    ++g_fake_station.connects;
    g_fake_station.name = name;
    g_fake_station.password = password;
    return ESP_OK;
}
esp_err_t Retry()
{
    ++g_fake_station.retries;
    return ESP_OK;
}
void CancelScan() { ++g_fake_station.cancels; }
esp_err_t Disconnect()
{
    ++g_fake_station.disconnects;
    g_fake_station.joined = false;
    return ESP_OK;
}
bool GetInfo(Info *out)
{
    if (!g_fake_station.joined) {
        *out = {};
        return false;
    }
    *out = g_fake_station.info;
    return true;
}

}  // namespace wifi_station
