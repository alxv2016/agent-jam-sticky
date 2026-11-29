// How the board leaves: the frame the glass keeps, then the panel's sleep, then deep sleep or power-off (APP_ARCHITECTURE §1;
// STICKY_HARDWARE_SPECS §5.3). The agent deck's Power button runs this
// sequence with the frame of its own it passes in. Everything under the LVGL lock.

#pragma once

#include <cstdint>

#include "lvgl.h"

namespace power_leave {

// How the board leaves: deep sleep or power off.
enum class How : uint8_t { kSleep, kPowerOff };

// The frame the glass keeps: builds the leaving screen into `screen`, the router's root for it (call ui::StyleScreen on it), as the board
// leaves by `how`.
using Frame = void (*)(lv_obj_t *screen, How how);

// The sequence, which does not return but when the board is still on: silences the buzzer, clears the RTC's wake, replaces the
// screens above home with `frame`, draws it in full, puts the panel to sleep and then powers off or sleeps. Call it from a timer, never
// from the click that asked (LeaveSoon).
void Leave(How how, Frame frame);

// `Leave` from a timer 50 ms on, not inside the click: the press has to finish before the board waits for the buttons to be released.
void LeaveSoon(How how, Frame frame);

}  // namespace power_leave
