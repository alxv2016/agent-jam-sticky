#include "lvgl_display.h"

#include "lvgl_display_priv.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace lvgl_display {

esp_err_t Start(const board::Display &display, bool *touch_ok, void (*first_screen)())
{
    // esp_lvgl_port runs LVGL's task, tick and lock; the display and inputs are ours, since it has no e-paper path.
    lvgl_port_cfg_t port = ESP_LVGL_PORT_INIT_CONFIG();
    port.task_stack = kTaskStackBytes;  // the frame is drawn, packed and sent on this task
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port), "lvgl_display", "LVGL port");

    if (!Lock()) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = StartDisplay(display);
    if (err == ESP_OK) {
        err = StartInput(touch_ok);
    }
    // The first screen under the same lock, so LVGL's task never draws the empty one before it.
    if (err == ESP_OK && first_screen != nullptr) {
        first_screen();
        FirstFrame();
        lv_refr_now(nullptr);
    }
    Unlock();
    return err;
}

esp_err_t Pause()
{
    TaskHandle_t lvgl = xTaskGetHandle("taskLVGL");  // esp_lvgl_port's
    ESP_RETURN_ON_FALSE(lvgl != nullptr && lvgl != xTaskGetCurrentTaskHandle(), ESP_ERR_INVALID_STATE, "lvgl_display",
                        "pause from another task");
    ESP_RETURN_ON_FALSE(ParkInput(), ESP_ERR_TIMEOUT, "lvgl_display", "input watcher");
    // Timers off and the tick stopped; with its timers off, the handler asks to run again in 1 ms, so the task is suspended too.
    const esp_err_t err = lvgl_port_stop();
    if (err != ESP_OK) {
        UnparkInput();
        return err;
    }
    vTaskSuspend(lvgl);
    return ESP_OK;
}

esp_err_t Resume()
{
    TaskHandle_t lvgl = xTaskGetHandle("taskLVGL");
    ESP_RETURN_ON_FALSE(lvgl != nullptr, ESP_ERR_INVALID_STATE, "lvgl_display", "no LVGL task");
    vTaskResume(lvgl);
    const esp_err_t err = lvgl_port_resume();
    UnparkInput();
    return err;
}

}  // namespace lvgl_display
