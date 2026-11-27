// A stand-in for ESP-IDF's nvs.h, for the host tests: one in-memory store of u8 values by namespace and key, kept across opens as
// the flash keeps them. A test reads or seeds g_host_nvs, and can make the next open fail.
#pragma once
#include <cstdint>
#include <map>
#include <string>

#include "esp_err.h"

typedef uint32_t nvs_handle_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t;
#define ESP_ERR_NVS_NOT_FOUND 0x1102

struct HostNvs {
    std::map<std::string, uint8_t> values;  // "namespace/key"
    std::string open_ns;
    int commits = 0;
    bool fail_open = false;
};
inline HostNvs g_host_nvs;

inline esp_err_t nvs_open(const char *ns, nvs_open_mode_t, nvs_handle_t *out)
{
    if (g_host_nvs.fail_open) {
        return ESP_FAIL;
    }
    g_host_nvs.open_ns = ns;
    *out = 1;
    return ESP_OK;
}
inline esp_err_t nvs_get_u8(nvs_handle_t, const char *key, uint8_t *out)
{
    const auto it = g_host_nvs.values.find(g_host_nvs.open_ns + "/" + key);
    if (it == g_host_nvs.values.end()) {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    *out = it->second;
    return ESP_OK;
}
inline esp_err_t nvs_set_u8(nvs_handle_t, const char *key, uint8_t value)
{
    g_host_nvs.values[g_host_nvs.open_ns + "/" + key] = value;
    return ESP_OK;
}
inline esp_err_t nvs_commit(nvs_handle_t)
{
    ++g_host_nvs.commits;
    return ESP_OK;
}
inline void nvs_close(nvs_handle_t) {}
