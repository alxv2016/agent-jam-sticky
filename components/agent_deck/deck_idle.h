// AUTO SLEEP (STICKY_AGENT_DECK §13): on battery, once Auto sleep's quiet has passed with no agent working or waiting on the person,
// the deck brings its mascot to rest, draws the glass in full, and light-sleeps with its Wi-Fi link kept — the glass keeping its
// frame, as e-paper does with nothing driving it. A button wakes it, its press only waking; a line from the bridge or the radio wakes
// LVGL's task, and a request or question wakes the deck. With the bridge on the cable or the USB cable powering it, it never sleeps.
// Ported from the agent deck's idle mode, without the backlight's dim: the glass here already holds what it shows.

#pragma once

#include <cstdint>

namespace agent_deck::idle {

// How often the quiet is looked at, awake; and how often the sleeping deck's watcher looks for a button, the cable or work.
inline constexpr uint32_t kLookMs = 1000;
inline constexpr uint32_t kWatchMs = 50;
// How often the watcher reads the USB cable's voltage while asleep.
inline constexpr uint32_t kPowerLookMs = 1000;
// Going to sleep, the glass is drawn in full and given this long, at least, to finish and its panel to rest; past kSettleMaxMs the
// deck sleeps whatever the panel says.
inline constexpr uint32_t kSettleMs = 1500;
inline constexpr uint32_t kSettleMaxMs = 10 * 1000;

// Whether work waits for LVGL's task: the bridge's lines, the radio's events; from the watcher's task.
using WaitingFn = bool (*)();
// Whether the bridge is on the cable; from any task.
using CableFn = bool (*)();

// Once at kReady, after the link and the radio, under the LVGL lock: power management with light sleep, the awake lock held, the wake
// sources, the watcher and the look. A part that fails leaves the deck awake, logged.
void Start(WaitingFn work_waiting, CableFn bridge_on_cable);
// Asleep: LVGL paused by the watcher. From any task — the server's drops the bridge's pings while it is.
bool Asleep();

}  // namespace agent_deck::idle
