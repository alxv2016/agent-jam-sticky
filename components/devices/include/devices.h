// The Sticky's devices beyond the glass and touch, each read the way Seeed's drivers and demos do: the SHT40, the
// LSM6DS3TR-C, the BQ27220, the PCF8563 on the sensor bus; the buzzer; the PDM microphone; the MicroSD card on the
// shared SPI2 bus (STICKY_HARDWARE_SPECS §4). Call Init() once the board is up. Every read is safe from any one task at
// a time; none is called from an interrupt.

#pragma once

#include <cstdint>
#include <ctime>

#include "esp_err.h"
#include "sounds.h"

namespace devices {

struct Present {
    bool sht40 = false;
    bool imu = false;
    bool gauge = false;
    bool rtc = false;
    bool buzzer = false;
};

// Adds every device to its bus and probes it; a device that does not answer is marked absent, never an error.
esp_err_t Init();
Present Found();

// --- SHT40 -------------------------------------------------------------------------------------------------------

struct Ambient {
    float temperature_c = 0;
    float humidity_pct = 0;
};
esp_err_t ReadAmbient(Ambient *out);

// --- LSM6DS3TR-C -------------------------------------------------------------------------------------------------

struct Motion {
    float accel_g[3] = {};
    float gyro_dps[3] = {};
};
esp_err_t ReadMotion(Motion *out);

// --- BQ27220 -----------------------------------------------------------------------------------------------------

struct Battery {
    int voltage_mv = 0;
    int current_ma = 0;  // negative while discharging
    int percent = 0;
    int health_pct = 0;
    int remaining_mah = 0;
    int full_mah = 0;
    float temperature_c = 0;
    int cycles = 0;
    bool scaled = false;  // the stock profile reads ten times high, and is divided (STICKY_HARDWARE_SPECS §1, §8)
    bool charging = false;  // the BQ25616's STAT low: charging now (STICKY_HARDWARE_SPECS §5.4)
};
esp_err_t ReadBattery(Battery *out);
// Power on the USB-C cable: VIN read through its divider (STICKY_HARDWARE_SPECS §5.4). With it and no bridge heard, the bridge is not
// running on the Mac (STICKY_AGENT_DECK §12).
bool UsbPresent();

// Light sleep's board side, for a feature that sleeps the chip (board.h; STICKY_AGENT_DECK §13): the pins kept through it and the GPIO
// wake, once; the buttons armed to wake it and disarmed after; whether one is down.
esp_err_t PrepareLightSleep();
esp_err_t ArmButtonWake();
void DisarmButtonWake();
bool AnyButtonDown();
// The motion wake (STICKY_HARDWARE_SPECS §6): the IMU's accelerometer alone at 26 Hz in low power, its wake-up detector latched; whether
// it fired since the last look, read over the bus — GPIO7 is shared with the gauge, so it is polled, not taken as an interrupt — which
// clears it; and the IMU back to 104 Hz for the awake deck, every write tried. Not supported without the IMU: the buttons alone wake the deck.
esp_err_t ArmMotionWake();
bool MotionWoke();
void DisarmMotionWake();

// --- PCF8563 -----------------------------------------------------------------------------------------------------

// The RTC's registers as they are: UTC, as SetUtc writes them (STICKY_AGENT_DECK §11). ESP_FAIL while its oscillator-stop flag says it
// was never set or lost its supply.
esp_err_t ReadClock(std::tm *out);
// Sets the RTC's registers to `when`, a UTC calendar time, as given (STICKY_HARDWARE_SPECS §4). One block write of the seven time
// registers, which also clears the oscillator-stop flag a never-set clock reads with. ESP_ERR_INVALID_STATE with no RTC, ESP_FAIL when
// the write or the date is refused (a date outside 1900 to 2099 or a day the month lacks).
esp_err_t SetClock(const std::tm &when);

// THE TIME: the RTC keeps UTC; Init() sets the system's clock from it, so time() and localtime_r() run from boot, local by the TZ the
// deck's time zone sets (STICKY_AGENT_DECK §11). Whether the time is known: the RTC held one at boot, or one was set since.
bool TimeKnown();
// The local time now, by the TZ set; ESP_ERR_NOT_FOUND while the time is not known.
esp_err_t ReadLocalTime(std::tm *out);
// Sets the time to `utc` seconds since 1970: the system's clock and the RTC. ESP_ERR_INVALID_ARG before utc_time.h's kKnownAfter; the
// system's clock is set even with no RTC, which then returns its error.
esp_err_t SetUtc(time_t utc);
// Sets the time to the local `when` by the TZ set, its seconds at 0 — the clock starts on the minute the person chose.
esp_err_t SetLocalTime(const std::tm &when);

// Whether the RTC's timer or alarm flag was set at boot — RTC_INTn low, which powers the board on from off
// (STICKY_HARDWARE_SPECS §5.2). Init reads the flags, then clears them, so RTC_INTn rests high.
bool RtcStartedBoard();
// Stops the RTC's timer and alarm, clears their flags and disables both interrupts: before any power-off, or an
// interrupt left low powers the board straight back on (STICKY_HARDWARE_SPECS §5.3).
esp_err_t ClearRtcWake();
// Counts down `seconds` (1–255) at 1 Hz, then holds RTC_INTn low until cleared — a power-on from off.
esp_err_t SetRtcWake(uint8_t seconds);

// --- The buzzer --------------------------------------------------------------------------------------------------

// One sound at a time, from a task of the buzzer's own; every call returns at once, from any task but an interrupt, and
// cuts whatever is playing — a tick never waits. A feature sounds an outcome by its word, DESIGN.md's sound token
// (sounds.h); a sound of its own is read as it plays, so pass a table that outlives it (a constexpr one). The format and
// how it maps to LEDC are sound_rules.h's.
void Play(sound::Word word);
void Play(const sound::Sound &sound);
void Silence();
void Tick();             // the press feedback, sound.tick: 30 ms at 4 kHz
void Tone(uint32_t ms);  // the full square at 4 kHz for this long, up to 65535 ms
// Claude's mascot's moments (sounds.h Moment): QueueMoment holds one a page's mascot told, from LVGL's task; PlayMoments
// plays those held, in the order told and never mixed, within sound.moments-max — one flipbook frame's hold — and drops the
// rest, as the glass's next refresh starts (the shell calls it from lvgl_display's frame hook; MASCOT §6). A press's tick
// cuts them, as it cuts any sound.
void QueueMoment(sound::Moment moment);
void PlayMoments();
// The mascot's music (sound.mascot-typing and its fellows), kept in time with its move: `music` from `began_us`
// (esp_timer_get_time's clock) — a page that joins a move part way starts it where the move is — the typing looping until
// StopMusic. Any other sound — a tick, a word, a frame's moments — plays over it, and the music sounds again where it
// would be by then. One at a time: a new one replaces it.
void PlayMusic(sound::Music music, int64_t began_us);
void StopMusic();
// Drops the moments held and not yet played: a page that stops its mascot, so none sounds over what comes next.
void DropMoments();
// The product's sound setting: muted, every call above is silent — a word, a sound, the press tick, the mascot's moments
// and its music — and what plays stops; Tone alone still sounds, the hardware test's check that the buzzer works. Unmuted
// at boot; any task.
void SetMuted(bool muted);
bool Muted();

// --- The PDM microphone ------------------------------------------------------------------------------------------

// Powers the microphone, lets it settle, reads `ms` of 16 kHz mono, powers it off, and gives the level as RMS and its peak.
esp_err_t ListenLevel(uint32_t ms, float *rms, int *peak);
// The same in steps, for a run of levels read with one settling (the console's `sound band`): StartListening powers the
// microphone and drops at least `settle_ms` of samples — its power-up and its filter's start, never in a level — and
// ReadLevel reads levels until StopListening powers it off. One listener at a time.
esp_err_t StartListening(uint32_t settle_ms);
esp_err_t ReadLevel(uint32_t ms, float *rms, int *peak);
void StopListening();

// --- MicroSD -----------------------------------------------------------------------------------------------------

struct Card {
    bool inserted = false;
    bool mounted = false;
    uint64_t capacity_mib = 0;
    int entries = 0;  // in the root, up to 99
    char name[16] = {};
};
// Checks card detect, mounts at /sdcard, reads the size and the root, and unmounts — the shared bus stays up.
esp_err_t ProbeCard(Card *out);

}  // namespace devices
