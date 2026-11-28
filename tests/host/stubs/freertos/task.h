// A stand-in for FreeRTOS's task.h, for the host tests: a task is never created, a delay returns at once, a notification goes nowhere.
#pragma once
#include <cstdint>
#include "freertos/FreeRTOS.h"
typedef void *TaskHandle_t;
inline BaseType_t xTaskCreate(void (*)(void *), const char *, uint32_t, void *, unsigned, TaskHandle_t *) { return pdFAIL; }
inline void vTaskDelay(TickType_t) {}
inline void vTaskDelete(TaskHandle_t) {}
inline unsigned uxTaskGetStackHighWaterMark(TaskHandle_t) { return 0; }
inline void xTaskNotifyGive(TaskHandle_t) {}
inline uint32_t ulTaskNotifyTake(BaseType_t, TickType_t) { return 0; }
