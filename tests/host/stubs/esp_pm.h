// A stand-in for ESP-IDF's esp_pm.h, for the host tests: no power management on the computer, so configuring it is refused, as on a
// build without CONFIG_PM_ENABLE, and a feature that sleeps the chip stays awake.
#pragma once
#include "esp_err.h"
typedef void *esp_pm_lock_handle_t;
typedef enum { ESP_PM_CPU_FREQ_MAX, ESP_PM_APB_FREQ_MAX, ESP_PM_NO_LIGHT_SLEEP } esp_pm_lock_type_t;
typedef struct {
    int max_freq_mhz;
    int min_freq_mhz;
    bool light_sleep_enable;
} esp_pm_config_t;
inline esp_err_t esp_pm_lock_create(esp_pm_lock_type_t, int, const char *, esp_pm_lock_handle_t *out)
{
    *out = nullptr;
    return ESP_ERR_NOT_SUPPORTED;
}
inline esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t) { return ESP_ERR_NOT_SUPPORTED; }
inline esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t) { return ESP_ERR_NOT_SUPPORTED; }
inline esp_err_t esp_pm_configure(const void *) { return ESP_ERR_NOT_SUPPORTED; }
