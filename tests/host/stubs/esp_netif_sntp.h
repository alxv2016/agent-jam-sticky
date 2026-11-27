// A stand-in for ESP-IDF's esp_netif_sntp.h, for the host tests: the config the deck fills, and a record of each start and stop that a
// test reads; a test calls the sync callback itself, as lwIP's task would.
#pragma once
#include <string>
#include <sys/time.h>

#include "esp_err.h"

typedef void (*esp_sntp_time_cb_t)(struct timeval *tv);
typedef struct {
    const char *servers[1];
    esp_sntp_time_cb_t sync_cb;
    bool start;
} esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(server) {{server}, nullptr, true}

struct HostSntp {
    bool on = false;
    int starts = 0;
    int stops = 0;
    std::string server;
    esp_sntp_time_cb_t sync_cb = nullptr;
};
inline HostSntp g_host_sntp;

inline esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config)
{
    g_host_sntp.on = true;
    ++g_host_sntp.starts;
    g_host_sntp.server = config->servers[0];
    g_host_sntp.sync_cb = config->sync_cb;
    return ESP_OK;
}
inline void esp_netif_sntp_deinit()
{
    g_host_sntp.on = false;
    ++g_host_sntp.stops;
}
