#include "deck_idle.h"

#include <algorithm>
#include <atomic>

#include "deck_model.h"
#include "deck_rules.h"
#include "devices.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "home_screen.h"
#include "lvgl.h"
#include "lvgl_display.h"
#include "router/router.h"
#include "sdkconfig.h"

namespace agent_deck::idle {

namespace {

constexpr const char *kTag = "deck_idle";
// The watcher's stack in PSRAM: it pauses and resumes LVGL, reads the buttons and the cable's voltage, reads and disarms the IMU's wake-up
// over the sensor bus (devices) and takes the awake lock. It never calls the flash driver nor esp_light_sleep_start(), which refuse a PSRAM
// stack — the chip sleeps from the idle task, through the lock. The I2C master driver is not flash-bound (its ISR is not IRAM-safe here,
// CONFIG_I2C_ISR_IRAM_SAFE off) and moves bytes through the controller's FIFO, no DMA, so buffers on this stack are fine.
constexpr uint32_t kWatchStack = 3072;
constexpr UBaseType_t kWatchPriority = 3;

enum class Sleep : uint8_t { kAwake, kSettling, kGoing, kAsleep };
using rules::Woke;

bool s_motion_armed = false;  // the IMU's wake-up detector armed for this sleep: without the IMU the buttons alone wake it

WaitingFn s_work_waiting = nullptr;
CableFn s_bridge_on_cable = nullptr;
lv_timer_t *s_look = nullptr;
uint32_t s_last_activity_ms = 0;
Sleep s_state = Sleep::kAwake;
uint32_t s_settle_from_ms = 0;
bool s_rested = false;  // the glass drawn in full at rest since the last wake that counts: a wake for a line alone sleeps again at once
bool s_can_sleep = false;
std::atomic<bool> s_asleep{false};
esp_pm_lock_handle_t s_awake = nullptr;  // held while the chip must not sleep: everywhere but asleep
TaskHandle_t s_watcher = nullptr;
int64_t s_asleep_at_us = 0;

// An agent working, or one waiting on the person: the deck never sleeps (the agent deck's rule). Nor while an overlay is open — a
// dialog, a select sheet, the keyboard: sleep never loses work (DESIGN → Accessibility).
bool AgentsBusy()
{
    if (router::OverlayOpen()) {
        return true;
    }
    for (size_t i = 0; i < model::AgentCount(); ++i) {
        const model::AgentState state = model::AgentAt(i)->state;
        if (state == model::AgentState::kWorking || state == model::AgentState::kNeedsYou) {
            return true;
        }
    }
    return model::QueueCount() > 0;
}

// On battery as far as the board can tell: no power on the USB cable and the bridge not heard on it.
bool OnBattery()
{
    return !devices::UsbPresent() && (s_bridge_on_cable == nullptr || !s_bridge_on_cable());
}

bool WorkWaiting()
{
    return s_work_waiting != nullptr && s_work_waiting();
}

uint32_t AutoSleepMs()
{
    return static_cast<uint32_t>(model::AutoSleepMinutes()) * 60u * 1000u;
}

// The wakes armed for a sleep let go: the buttons, and the IMU back to its awake rate.
void Disarm()
{
    devices::DisarmButtonWake();
    if (s_motion_armed) {
        devices::DisarmMotionWake();
        s_motion_armed = false;
    }
}

// Back awake, on LVGL's task: the mascot's move again, the quiet counted from now. A sleep handed to the watcher but not yet taken is
// called off: the watcher looks at the state under the lock before it pauses LVGL.
void Wake(const char *why)
{
    if (s_state == Sleep::kGoing) {
        Disarm();
    }
    if (s_state == Sleep::kSettling || s_state == Sleep::kGoing) {
        s_state = Sleep::kAwake;
    }
    s_rested = false;
    home::Rest(false);
    ESP_LOGI(kTag, "awake: %s", why);
}

// The quiet has passed: the mascot to rest and the glass drawn in full before the first sleep since a wake that counts, and again
// whenever a partial refresh has drawn on it since — a record taken while the deck woke for a line — so the frame it sleeps on carries
// no partial's traces (DESIGN principles 3 and 4).
void Settle(uint32_t now)
{
    s_state = Sleep::kSettling;
    s_settle_from_ms = now;
    if (!s_rested || lvgl_display::GetStats().partials > 0) {
        home::Rest(true);
        lvgl_display::RequestFull();
        lvgl_display::Redraw();
        s_rested = true;
        ESP_LOGI(kTag, "going to sleep after %u min of quiet", static_cast<unsigned>(model::AutoSleepMinutes()));
    }
}

// On LVGL's task: the buttons and the motion wake armed, then the watcher, which pauses LVGL — this task cannot pause itself.
void Enter()
{
    if (devices::ArmButtonWake() != ESP_OK) {
        devices::DisarmButtonWake();
        s_state = Sleep::kAwake;
        s_can_sleep = false;
        ESP_LOGE(kTag, "the buttons would not arm: the deck stays awake");
        return;
    }
    const esp_err_t motion = devices::ArmMotionWake();
    s_motion_armed = motion == ESP_OK;
    if (motion != ESP_OK && motion != ESP_ERR_NOT_SUPPORTED) {
        devices::DisarmMotionWake();  // part-armed: back to the awake rate
        ESP_LOGW(kTag, "the motion wake would not arm: the buttons alone wake the deck");
    }
    s_state = Sleep::kGoing;
    xTaskNotifyGive(s_watcher);
}

const char *WokeName(Woke woke)
{
    switch (woke) {
    case Woke::kButton: return "a button";
    case Woke::kMotion: return "motion";
    case Woke::kCable: return "the cable";
    case Woke::kWork: return "a line or the radio";
    case Woke::kNone: break;
    }
    return "nothing";
}

// On LVGL's task, after a button, motion or the cable woke the deck: the mascot's move again. Run there, not on the watcher's small stack.
void WakeOnLvgl(void *why)
{
    s_last_activity_ms = lv_tick_get();
    Wake(static_cast<const char *>(why));
}

// From the watcher, holding LVGL's lock: everything Enter and the pause did undone. A button wakes the deck, its press taken whole by
// the input watcher; motion wakes it with nothing to take; the cable wakes it too, and keeps it awake while it is in; work leaves it resting for LVGL's task to take — a
// request wakes it through its news, anything else lets the look send it back to sleep.
void Exit(Woke woke)
{
    s_asleep.store(false);
    if (esp_pm_lock_acquire(s_awake) != ESP_OK) {
        ESP_LOGE(kTag, "the awake lock");
    }
    Disarm();
    esp_err_t resumed = lvgl_display::Resume();
    for (int tries = 1; resumed != ESP_OK && tries < 3; ++tries) {
        vTaskDelay(pdMS_TO_TICKS(10));
        resumed = lvgl_display::Resume();  // LVGL left paused would freeze the deck with nothing to wake it
    }
    if (resumed != ESP_OK) {
        ESP_LOGE(kTag, "LVGL resume: %s", esp_err_to_name(resumed));
    }
    s_state = Sleep::kAwake;
    ESP_LOGI(kTag, "woken by %s after %lld ms", WokeName(woke), static_cast<long long>((esp_timer_get_time() - s_asleep_at_us) / 1000));
    if (rules::WakesDeck(woke)) {
        lv_async_call(WakeOnLvgl, const_cast<char *>(WokeName(woke)));
    }
}

// What ends a sleep, looked at every kWatchMs (rules::WokeBy): a button, the deck moved (the IMU's latched wake-up, read over the bus),
// the cable — the bridge heard on it, or its voltage every kPowerLookMs — or work for LVGL's task.
Woke PollWake(bool power_look)
{
    const bool button = devices::AnyButtonDown();
    const bool motion = s_motion_armed && devices::MotionWoke();  // read whatever else holds: the latch let go
    const bool cable = (s_bridge_on_cable != nullptr && s_bridge_on_cable()) || (power_look && devices::UsbPresent());
    return rules::WokeBy(button, motion, cable, WorkWaiting());
}

void WatchTask(void *)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        lvgl_display::Lock();
        bool paused = false;
        if (s_state == Sleep::kGoing) {
            paused = lvgl_display::Pause() == ESP_OK;
            if (paused) {
                s_state = Sleep::kAsleep;
                s_asleep.store(true);
                s_asleep_at_us = esp_timer_get_time();
                ESP_LOGI(kTag, "asleep");
            } else {
                Disarm();
                s_state = Sleep::kAwake;
                s_can_sleep = false;
                ESP_LOGE(kTag, "LVGL would not pause: the deck stays awake");
            }
        }
        lvgl_display::Unlock();
        if (!paused) {
            continue;
        }
        if (esp_pm_lock_release(s_awake) != ESP_OK) {
            ESP_LOGE(kTag, "the awake lock would not let go: the chip stays awake while the deck rests");
        }
        uint32_t since_power_ms = 0;
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(kWatchMs));
            since_power_ms += kWatchMs;
            const bool power_look = since_power_ms >= kPowerLookMs;
            if (power_look) {
                since_power_ms = 0;
            }
            const Woke woke = PollWake(power_look);
            if (woke != Woke::kNone) {
                lvgl_display::Lock();
                Exit(woke);
                lvgl_display::Unlock();
                break;
            }
        }
    }
}

// Power management with automatic light sleep, the awake lock taken first so nothing changes until the deck sleeps; the board's pins
// kept through sleep; the watcher. A part that fails leaves the deck awake.
void SleepInit()
{
    if (esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "deck_awake", &s_awake) != ESP_OK || esp_pm_lock_acquire(s_awake) != ESP_OK) {
        ESP_LOGE(kTag, "no awake lock: the deck never sleeps");
        return;
    }
    esp_pm_config_t pm = {};
    pm.max_freq_mhz = CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ;
    pm.min_freq_mhz = CONFIG_XTAL_FREQ;
    pm.light_sleep_enable = true;
    esp_err_t err = esp_pm_configure(&pm);
    if (err == ESP_OK) {
        err = devices::PrepareLightSleep();
    }
    if (err != ESP_OK) {
        ESP_LOGE(kTag, "power management or the board's sleep pins: %s — the deck never sleeps", esp_err_to_name(err));
        return;
    }
    if (xTaskCreateWithCaps(WatchTask, "idle_watch", kWatchStack, nullptr, kWatchPriority, &s_watcher,
                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        ESP_LOGE(kTag, "no memory for the watcher: the deck never sleeps");
        return;
    }
    s_can_sleep = true;
}

void OnLook(lv_timer_t *)
{
    const uint32_t now = lv_tick_get();
    const bool busy = AgentsBusy();
    if (busy) {
        s_last_activity_ms = now;
    }
    const uint32_t input = lv_display_get_inactive_time(nullptr);
    const uint32_t quiet = std::min(input, lv_tick_diff(now, s_last_activity_ms));
    if (s_rested && s_state == Sleep::kAwake && input < lv_tick_diff(now, s_settle_from_ms)) {
        Wake("input");  // a key or a touch since the deck rested: its mascot moves again
    }
    // The cable's voltage is read only once the quiet has passed: eight ADC samples a second for nothing otherwise.
    const bool due = s_can_sleep && quiet >= AutoSleepMs() && rules::SleepDue(quiet, AutoSleepMs(), OnBattery(), busy, WorkWaiting());
    if (s_state == Sleep::kAwake && due) {
        Settle(now);
    } else if (s_state == Sleep::kSettling && !due) {
        Wake(busy ? "an agent busy" : "input or the cable");
    } else if (s_state == Sleep::kSettling &&
               rules::SettleDone(lv_tick_diff(now, s_settle_from_ms), lvgl_display::GlassAtRest(), kSettleMs, kSettleMaxMs)) {
        Enter();
    }
}

// News that counts: the quiet starts again, and a deck resting or going to sleep stays up.
void Activity(const char *why)
{
    s_last_activity_ms = lv_tick_get();
    if (s_rested || s_state == Sleep::kSettling || s_state == Sleep::kGoing) {
        Wake(why);
    }
}

void OnModel(const model::Change &change, void *)
{
    switch (change.event) {
    case model::Event::kRequestOpened: Activity("a request"); break;
    case model::Event::kLinkAnnounced: Activity("the link"); break;
    case model::Event::kAgent:
        if (change.added) {
            Activity("an agent");
        }
        break;
    default: break;  // an agent's record resent, usage, a setting: no news that keeps the deck up
    }
}

}  // namespace

void Start(WaitingFn work_waiting, CableFn bridge_on_cable)
{
    s_work_waiting = work_waiting;
    s_bridge_on_cable = bridge_on_cable;
    s_last_activity_ms = lv_tick_get();
    s_look = lv_timer_create(OnLook, kLookMs, nullptr);
    if (s_look == nullptr || model::Subscribe(OnModel, nullptr) == 0) {
        ESP_LOGE(kTag, "no timer or observer: the deck never sleeps");
        return;
    }
    SleepInit();
}

bool Asleep()
{
    return s_asleep.load();
}

}  // namespace agent_deck::idle
