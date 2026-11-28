#include "deck_store.h"

#include <cstdlib>
#include <ctime>

#include "deck_model.h"
#include "deck_rules.h"
#include "esp_log.h"
#include "lvgl.h"
#include "nvs.h"

namespace agent_deck::store {

namespace {

constexpr const char *kTag = "deck_store";
constexpr const char *kSound = "sound";            // 1 on, 0 off
constexpr const char *kAutoSleep = "auto_sleep";   // minutes, model::kAutoSleepMin to kAutoSleepMax
constexpr const char *kTimeZone = "time_zone";     // an index into rules::kTimeZones
constexpr const char *kWifi = "wifi";              // the settings' Wi-Fi switch, 1 on
constexpr const char *kInvert = "invert";          // Invert screen, 1 on

lv_timer_t *s_save = nullptr;
bool s_pending = false;  // a change waits for s_save
int s_zone = -1;  // the zone the TZ holds now

void Save(lv_timer_t *timer)
{
    lv_timer_pause(timer);
    s_pending = false;
    nvs_handle_t nvs = 0;
    esp_err_t err = nvs_open(kNamespace, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        const struct {
            const char *key;
            uint8_t value;
        } keys[] = {
            {kSound, static_cast<uint8_t>(model::SoundOn() ? 1 : 0)},
            {kAutoSleep, static_cast<uint8_t>(model::AutoSleepMinutes())},
            {kTimeZone, static_cast<uint8_t>(model::TimeZone())},
            {kWifi, static_cast<uint8_t>(model::WifiOn() ? 1 : 0)},
            {kInvert, static_cast<uint8_t>(model::InvertOn() ? 1 : 0)},
        };
        for (const auto &k : keys) {
            if (err == ESP_OK) {
                err = nvs_set_u8(nvs, k.key, k.value);
            }
        }
        if (err == ESP_OK) {
            err = nvs_commit(nvs);
        }
        nvs_close(nvs);
    }
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "the settings not kept: %s", esp_err_to_name(err));
    }
}

void OnModel(const model::Change &change, void *)
{
    if (change.event != model::Event::kSettings && change.event != model::Event::kSound) {
        return;
    }
    if (model::TimeZone() != s_zone) {
        ApplyZone(model::TimeZone());
    }
    s_pending = true;
    lv_timer_reset(s_save);
    lv_timer_resume(s_save);
}

}  // namespace

void ApplyZone(int index)
{
    s_zone = index;
    setenv("TZ", rules::kTimeZonePosix[index], 1);
    tzset();
}

void Flush()
{
    if (s_pending && s_save != nullptr) {
        Save(s_save);
    }
}

bool Load()
{
    nvs_handle_t nvs = 0;
    const bool opened = nvs_open(kNamespace, NVS_READONLY, &nvs) == ESP_OK;
    if (opened) {
        uint8_t v = 0;
        if (nvs_get_u8(nvs, kSound, &v) == ESP_OK) {
            model::SetSoundOn(v != 0);
        }
        if (nvs_get_u8(nvs, kAutoSleep, &v) == ESP_OK) {
            model::SetAutoSleepMinutes(v);  // off the list: the nearest step the setting offers
        }
        if (nvs_get_u8(nvs, kTimeZone, &v) == ESP_OK) {
            model::SetTimeZone(v);  // past the list: its last zone
        }
        if (nvs_get_u8(nvs, kWifi, &v) == ESP_OK) {
            model::SetWifiOn(v != 0);
        }
        if (nvs_get_u8(nvs, kInvert, &v) == ESP_OK) {
            model::SetInvertOn(v != 0);
        }
        nvs_close(nvs);
    } else {
        // A deck never set has no namespace yet: its first save makes it.
        ESP_LOGI(kTag, "no settings kept: the deck starts with its own");
    }
    ApplyZone(model::TimeZone());
    return opened;
}

bool Watch()
{
    s_save = lv_timer_create(Save, kSaveDelayMs, nullptr);
    if (s_save == nullptr) {
        return false;
    }
    lv_timer_pause(s_save);
    return model::Subscribe(OnModel, nullptr) != 0;
}

}  // namespace agent_deck::store
