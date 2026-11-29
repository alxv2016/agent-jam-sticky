// The bench console: lines typed on UART0 through the CH343P run bench commands, so a test can be started and read from a
// computer (tests/bench/). `shot` sends the one-bit frame on the glass; `key up|down|ok|hold [n]` presses a button through
// the real input path; `speed [n]` picks the partial refresh's tuning; `clean [n] [dither]` clears image retention;
// `sound [name|band|ab]` lists, plays or measures the buzzer's sounds; `time <unix seconds>` sets the clock; `help` lists
// them. It draws no screen of its own. It also logs what started the board, once at boot (STICKY_HARDWARE_SPECS §5.2).
// It meets the shell only through app_hooks (APP_ARCHITECTURE §2).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "app_hooks.h"
#include "board.h"
#include "design_tokens.h"
#include "devices.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl_display.h"
#include "sound_ab.h"
#include "sounds.h"
#include "uart_line/uart_line.h"
#include "ui.h"

namespace bench_console {
namespace {

namespace dt = design_tokens;
constexpr const char *kTag = "bench_console";

// What started the board, decided once at boot from the RTC's flag, USB and the chip's reset reason, so plugging USB in
// later never changes it (STICKY_HARDWARE_SPECS §5.2, §6).
const char *s_started_by = "restart";

void NoteStart()
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  // the RTC's flag counts only here: a power-on from off is the one start it can cause
        s_started_by = devices::RtcStartedBoard() ? "RTC timer" : board::UsbPresent() ? "USB" : "OK button";
        break;
    case ESP_RST_DEEPSLEEP: s_started_by = "deep-sleep wake"; break;
    default: s_started_by = "restart"; break;
    }
    ESP_LOGI(kTag, "started by: %s", s_started_by);
}

// The glass as base64 lines, each marked so a log line landing between them is told apart:
//   @shot begin 800 480 mono1   then   @shot <64 base64 characters>   …   then   @shot end <bytes> <crc32>
void SendShot()
{
    static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    constexpr size_t kBytes = 800 * 480 / 8;
    if (!lvgl_display::Lock()) {
        return;
    }
    const uint8_t *frame = lvgl_display::GlassFrame();
    if (frame == nullptr) {
        lvgl_display::Unlock();
        std::printf("@shot none\n");
        return;
    }
    uint8_t *copy = static_cast<uint8_t *>(heap_caps_malloc(kBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (copy != nullptr) {
        std::memcpy(copy, frame, kBytes);
    }
    lvgl_display::Unlock();
    if (copy == nullptr) {
        std::printf("@shot none\n");
        return;
    }
    uint32_t crc = 0xFFFFFFFFu;  // CRC-32, as zlib's crc32
    for (size_t i = 0; i < kBytes; ++i) {
        crc ^= copy[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    std::printf("@shot begin 800 480 mono1\n");
    char line[80];
    for (size_t at = 0; at < kBytes; at += 48) {
        size_t o = 0;
        for (size_t i = at; i < at + 48 && i < kBytes; i += 3) {
            const uint32_t v = (copy[i] << 16) | (copy[i + 1] << 8) | copy[i + 2];
            line[o++] = kB64[(v >> 18) & 63];
            line[o++] = kB64[(v >> 12) & 63];
            line[o++] = kB64[(v >> 6) & 63];
            line[o++] = kB64[v & 63];
        }
        line[o] = '\0';
        std::printf("@shot %s\n", line);
        // stdout spins on the UART's FIFO: yield after each line, or the idle task starves and the task watchdog
        // fires partway through the five-second shot.
        vTaskDelay(1);
    }
    std::printf("@shot end %u %08lx\n", static_cast<unsigned>(kBytes), static_cast<unsigned long>(~crc));
    fflush(stdout);
    heap_caps_free(copy);
}

void SetSpeed(const char *arg)
{
    const int preset = std::atoi(arg);
    if (lvgl_display::Lock()) {
        const esp_err_t err = lvgl_display::SetTuning(preset);
        lvgl_display::Unlock();
        std::printf("speed %d: %s (%s)\n", preset, lvgl_display::TuningName(lvgl_display::Tuning()),
                    esp_err_to_name(err));
    }
}

// `clean [n] [dither]`: clears image retention from the glass — a pose held in a dithered fill after hours of one move
// — by n cycles of full refreshes by the OTP's own balanced waveform (STICKY_EPAPER_WAVEFORMS §2), then the screen
// drawn again in full. Plain, a cycle is the whole glass black, then white. `dither`, it is the dark dither, one pixel
// in four white — then white, the dither again, black and white: the dither's lone pixels and their neighbours each
// driven both ways. Each full refresh steps the dither's phase (glass_rules.h), and five fills a cycle against four
// phases puts the dither's dot on every corner of its block over four cycles, so a dither clean wants four or more. n
// is 1 to 20, 5 by default; about 7 s a plain cycle, 17 s a dither one. A cover on LVGL's top layer holds the fill, so
// the screens under it keep their state.
void CleanWord(const char *arg)
{
    // A full refresh, then the hold that keeps two from running back to back — as long again (STICKY_DESIGN_TOKENS §5): 1.58 s at
    // most on either board (STICKY_EPAPER_WAVEFORMS §4), so a fill set sooner replaces the last before it is drawn.
    constexpr int kFullMs = 3400;
    int cycles = 5;
    char mode[8] = {};
    const int read = arg[0] != '\0' ? std::sscanf(arg, "%d %7s", &cycles, mode) : 0;
    const bool dither = read == 2 && std::strcmp(mode, "dither") == 0;
    if ((arg[0] != '\0' && read < 1) || (read == 2 && !dither)) {
        std::printf("clean: a count of cycles, 1 to 20, and `dither` for the dark dither\n");
        return;
    }
    if (cycles < 1 || cycles > 20) {
        std::printf("clean: %d cycles is off 1 to 20, so %d\n", cycles, std::clamp(cycles, 1, 20));
    }
    cycles = std::clamp(cycles, 1, 20);
    const lv_color_t black = ui::Level(dt::kColorTextPrimary);
    const lv_color_t white = ui::Level(dt::kColorBackground);
    // The dark dither, even over the whole glass: never the mascot's body colour, a fade the glass would shade by the mascot's rows
    // beneath the cover (STICKY_DESIGN_TOKENS §4.1).
    const lv_color_t body = ui::Fill(dt::kColorScalePrimary1);
    const lv_color_t plain[] = {black, white};
    const lv_color_t dithered[] = {body, white, body, black, white};
    const lv_color_t *fills = dither ? dithered : plain;
    const int per_cycle = dither ? 5 : 2;
    lv_obj_t *cover = nullptr;
    for (int i = 0; i < per_cycle * cycles; ++i) {
        (void)lvgl_display::Lock();  // no timeout: it waits as long as it takes
        if (cover == nullptr) {  // made with its first fill under one lock, so no frame shows it in another colour
            cover = lv_obj_create(lv_layer_top());
            lv_obj_remove_style_all(cover);
            lv_obj_set_size(cover, lv_pct(100), lv_pct(100));
            lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
        }
        lv_obj_set_style_bg_color(cover, fills[i % per_cycle], 0);
        lvgl_display::RequestFull();
        lvgl_display::Unlock();
        vTaskDelay(pdMS_TO_TICKS(kFullMs));
    }
    (void)lvgl_display::Lock();
    lv_obj_delete(cover);
    lvgl_display::RequestFull();
    lvgl_display::Unlock();
    std::printf("clean: %d %s cycles, the screen drawn again\n", cycles, dither ? "dither" : "black and white");
}

// `key up|down|ok|hold [n]`: presses a button n times (1 to 20) through the real input path, so a bench script can walk
// the screens a person would press to; each press waits out a full refresh before the next, so no OK lands in one. As on the
// buttons, with no ring on the glass — a screen just opened, or after a touch — the first press only shows the ring
// (DESIGN → Focus and input): `key down` there rings, and the next `key down` moves.
void PressKeys(const char *arg)
{
    constexpr int kBetweenMs = 1800;  // over a full refresh on either board, 1.58 s at most (STICKY_EPAPER_WAVEFORMS §4)
    char which[8] = {};
    int count = 1;
    if (std::sscanf(arg, "%7s %d", which, &count) < 1) {
        std::printf("key: up, down, ok or hold, and a count\n");
        return;
    }
    using lvgl_display::Button;
    const bool hold = std::strcmp(which, "hold") == 0;
    Button button;
    if (std::strcmp(which, "up") == 0) {
        button = Button::kUp;
    } else if (std::strcmp(which, "down") == 0) {
        button = Button::kDown;
    } else if (std::strcmp(which, "ok") == 0 || hold) {
        button = Button::kOk;
    } else {
        std::printf("key: up, down, ok or hold, and a count\n");
        return;
    }
    count = std::clamp(count, 1, 20);
    for (int i = 0; i < count; ++i) {
        if (i > 0) {
            vTaskDelay(pdMS_TO_TICKS(kBetweenMs));
        }
        lvgl_display::PressButton(button, hold);
    }
    std::printf("key %s x%d\n", which, count);
}

// `sound`: lists the sound words; `sound <name>` plays one; `sound ab <name>` plays a deck sound two ways (sound_ab.h); `sound band` measures the
// buzzer's band with the board's own microphone (STICKY_HARDWARE_SPECS §4.2). The microphone is powered once and settles
// before anything is read — a fresh power-up swings louder than the room, which made every reading but 4 kHz look quieter
// than silence — then the room with the buzzer off, then each pitch the same way: a held full square, a moment for the coil
// to ring up, the level, silence, a moment for the room to go still. In dB against the 4 kHz resonance. The microphone sits a
// few centimetres from the buzzer in the same case, so the numbers are the board's own, its case and the microphone's
// response with them; the microphone's 16 kHz filter may take some of 7 kHz.
constexpr uint16_t kBandHz[] = {1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500, 5000, 5500, 6000, 7000};
constexpr uint32_t kBandListenMs = 300;
constexpr uint32_t kBandRingUpMs = 50;   // the coil up to its level before the reading
constexpr uint32_t kBandStillMs = 100;   // the coil and the room still before the next
constexpr uint32_t kBandSettleMs = 500;  // the microphone's first settling, longer than a level's: one run, every reading
// Each pitch sounds this long: the ring-up, then the reading, with room over.
constexpr uint16_t kBandHoldMs = 600;
static_assert(kBandRingUpMs + kBandListenMs < kBandHoldMs, "each reading ends while its pitch still sounds");

constexpr size_t kBandCount = sizeof(kBandHz) / sizeof(kBandHz[0]);

// One held note per pitch, a table that outlives its playing, as devices::Play asks.
constexpr std::array<devices::sound::Note, kBandCount> BandNotes()
{
    std::array<devices::sound::Note, kBandCount> notes = {};
    for (size_t i = 0; i < kBandCount; ++i) {
        notes[i] = {devices::sound::Wave::kPulse50, kBandHz[i], 0, kBandHoldMs, 255};
    }
    return notes;
}
constexpr std::array<devices::sound::Note, kBandCount> kBandNotes = BandNotes();

void MeasureBand()
{
    devices::Silence();
    if (devices::StartListening(kBandSettleMs) != ESP_OK) {
        std::printf("sound band: the microphone did not answer\n");
        return;
    }
    float quiet = 0;
    float rms[kBandCount] = {};
    int peak = 0;
    float at_resonance = 0;
    esp_err_t err = devices::ReadLevel(kBandListenMs, &quiet, &peak);
    // The microphone is read without a break, so its buffer never overflows and every reading is of its own moment; what
    // it hears while the coil rings up and while the room goes still is read and dropped.
    float dropped = 0;
    for (size_t i = 0; i < kBandCount && err == ESP_OK; ++i) {
        devices::Play({&kBandNotes[i], 1});
        err = devices::ReadLevel(kBandRingUpMs, &dropped, &peak);
        if (err == ESP_OK) {
            err = devices::ReadLevel(kBandListenMs, &rms[i], &peak);
        }
        devices::Silence();
        if (err == ESP_OK) {
            err = devices::ReadLevel(kBandStillMs, &dropped, &peak);
        }
        if (kBandHz[i] == devices::sound::kResonanceHz) {
            at_resonance = rms[i];
        }
    }
    devices::StopListening();
    if (err != ESP_OK) {
        std::printf("sound band: the microphone stopped (%s)\n", esp_err_to_name(err));
        return;
    }
    std::printf("sound band: room %.1f rms\n", quiet);
    for (size_t i = 0; i < kBandCount; ++i) {
        const float db = at_resonance > 0 && rms[i] > 0 ? 20.0f * std::log10(rms[i] / at_resonance) : 0.0f;
        std::printf("sound band: %5u Hz  %8.1f rms  %+5.1f dB\n", static_cast<unsigned>(kBandHz[i]), rms[i], db);
    }
}

// `time <unix seconds>`: the time from the Mac on the cable — `date +%s` — until the network sets it (STICKY_AGENT_DECK §11).
void SetTimeWord(const char *arg)
{
    char *end = nullptr;
    const long long seconds = std::strtoll(arg, &end, 10);
    if (end == arg || *end != '\0') {
        std::printf("time: a Unix time in seconds, as `date +%%s` prints it\n");
        return;
    }
    const esp_err_t err = devices::SetUtc(static_cast<time_t>(seconds));
    std::tm local{};
    if (devices::ReadLocalTime(&local) == ESP_OK) {
        char words[32];
        std::strftime(words, sizeof words, "%Y-%m-%d %H:%M %Z", &local);
        std::printf("time: %s%s\n", words, err == ESP_OK ? "" : ", the RTC not set");
    } else {
        std::printf("time: not set (%s)\n", esp_err_to_name(err));
    }
}

void SoundCommand(const char *arg)
{
    using devices::sound::kSounds;
    if (arg[0] == '\0') {
        for (const devices::sound::NamedSound &n : kSounds) {
            std::printf("sound %-16s %s, %s, %u ms\n", n.id, n.name, n.what,
                        static_cast<unsigned>(devices::sound::LengthMs(n.sound)));
        }
        return;
    }
    if (std::strcmp(arg, "band") == 0) {
        MeasureBand();
        return;
    }
    if (std::strncmp(arg, "ab", 2) == 0 && (arg[2] == '\0' || arg[2] == ' ')) {
        SoundAb(arg[2] == ' ' ? arg + 3 : arg + 2);
        return;
    }
    for (const devices::sound::NamedSound &n : kSounds) {
        if (std::strcmp(arg, n.id) == 0) {
            devices::Play(n.sound);
            std::printf("sound %s: %s, %s\n", n.id, n.name, n.what);
            return;
        }
    }
    std::printf("sound: no sound \"%s\" (try: sound)\n", arg);
}

// The console's lines, handed from uart_line's reader to the console's own task: a command runs there, on an internal stack,
// as it always has — the reader's task keeps to copying (uart_line.h).
struct ConsoleLine {
    char text[64];
};
QueueHandle_t s_console_lines = nullptr;

// Every line no prefix claims reaches here — a garbled line from the bridge too, which can carry a secret — so a copy is wiped
// once used and a line is never echoed back (uart_line.h).
void WipeConsoleLine(ConsoleLine &line)
{
    volatile char *wipe = line.text;
    for (size_t i = 0; i < sizeof(line.text); ++i) {
        wipe[i] = '\0';
    }
}

void OnConsoleLine(char *line, size_t len)
{
    ConsoleLine copy{};
    std::memcpy(copy.text, line, std::min(len, sizeof(copy.text) - 1));
    if (s_console_lines != nullptr && xQueueSend(s_console_lines, &copy, 0) != pdTRUE) {
        ESP_LOGW(kTag, "console: busy, a line dropped");
    }
    WipeConsoleLine(copy);
}

void ConsoleTask(void *)
{
    ConsoleLine next{};
    for (;;) {
        if (xQueueReceive(s_console_lines, &next, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        const char *line = next.text;
        if (std::strcmp(line, "shot") == 0) {
            SendShot();
        } else if (std::strncmp(line, "speed ", 6) == 0) {
            SetSpeed(line + 6);
        } else if (std::strcmp(line, "speed") == 0) {
            for (int i = 0; i < lvgl_display::TuningCount(); ++i) {
                std::printf("speed %d: %s%s\n", i, lvgl_display::TuningName(i), i == lvgl_display::Tuning() ? " (now)" : "");
            }
        } else if (std::strncmp(line, "key ", 4) == 0) {
            PressKeys(line + 4);
        } else if (std::strcmp(line, "sound") == 0 || std::strncmp(line, "sound ", 6) == 0) {
            SoundCommand(line[5] == ' ' ? line + 6 : "");
        } else if (std::strcmp(line, "clean") == 0 || std::strncmp(line, "clean ", 6) == 0) {
            CleanWord(line[5] == ' ' ? line + 6 : "");
        } else if (std::strcmp(line, "time") == 0 || std::strncmp(line, "time ", 5) == 0) {
            SetTimeWord(line[4] == ' ' ? line + 5 : "");
        } else if (std::strcmp(line, "help") == 0) {
            std::printf("commands: shot, key up|down|ok|hold [n], speed [n], clean [n] [dither] (dither: 4 or more), "
                        "sound [name|band|ab], time <unix seconds>, mock (the agent deck's), help\n");
        } else if (line[0] != '\0') {
            ESP_LOGW(kTag, "console: unknown command (try: help)");
        }
        WipeConsoleLine(next);
    }
}

// The console reads UART0 through uart_line, which it shares with the agent deck's link: every line no other reader's prefix
// claims is the console's (STICKY_HARDWARE_SPECS §2).
void StartConsole()
{
    s_console_lines = xQueueCreate(4, sizeof(ConsoleLine));
    if (s_console_lines == nullptr || uart_line::Start() != ESP_OK) {
        ESP_LOGW(kTag, "console: UART0's line did not start; no commands");
        return;
    }
    uart_line::SetDefaultReader(OnConsoleLine);
    xTaskCreate(ConsoleTask, "bench_console", 4096, nullptr, 2, nullptr);
    ESP_LOGI(kTag, "console ready: shot, key, speed, clean, sound, time, help");
}

}  // namespace

void Install()
{
    app_hooks::OnBoot(app_hooks::Phase::kReady, NoteStart);
    app_hooks::OnBoot(app_hooks::Phase::kReady, StartConsole);
}

}  // namespace bench_console
