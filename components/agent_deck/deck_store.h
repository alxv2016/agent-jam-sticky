// The settings the deck keeps across a power-off — Sound, Invert screen, Auto sleep, the time zone and the Wi-Fi switch — in NVS, a
// byte each under kNamespace, and the time zone applied to the clock as a POSIX TZ (STICKY_AGENT_DECK §11). Ported from the agent deck's settings store.
// LVGL only besides NVS, so the host tests build it; Watch() and what follows run on LVGL's task, whose stack is internal RAM, as a
// flash write needs.

#pragma once

#include <cstdint>

namespace agent_deck::store {

inline constexpr const char *kNamespace = "deck";
// A run of steps — Auto sleep pressed up four times — is written once, this long after the last one, so the flash takes one write.
inline constexpr uint32_t kSaveDelayMs = 1000;

// Before anything is drawn: each setting kept, into the model, the zone applied. A value off its range takes the nearest one the
// setting offers; one never kept, the model's own start. False when NVS could not be opened: nothing kept, the same starts.
bool Load();

// Once, under the LVGL lock: the model's settings followed — a change written kSaveDelayMs after the last one, the zone applied at
// once. False with no observer slot or timer to give.
bool Watch();

// The TZ for zone `index`, rules::kTimeZonePosix's rule: localtime_r() follows it from now on.
void ApplyZone(int index);

// A change still waiting its kSaveDelayMs written now: before the board leaves, so the last press is kept.
void Flush();

}  // namespace agent_deck::store
