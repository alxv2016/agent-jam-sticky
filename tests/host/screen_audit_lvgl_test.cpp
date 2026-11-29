// The screen audit: every screen of the agent deck — the app's real screens, built by its own code (components/agent_deck, linked
// below, its routes registered and home claimed by agent_deck::Install) on LVGL's real renderer with the real Bitcount fonts and
// widgets, 480 x 800, each pixel read as the glass reads it (`OneBitWhite`). Home's states: the startup screen, the carousel's
// overview and an agent's page — a session, a sub-agent, one that needs you with its Review — and standby. The routes
// (agent_deck/deck_flow.h): the needs-you list, a request, a question, the closed-request page answered and timed out, the
// settings, and the Wi-Fi page in each of its stages; a request closed elsewhere, its stacked status block in place of the request;
// the overlays — the time zone's select sheet and the Wi-Fi page's Forget dialog. A paged screen is a view a page, turned by a
// swipe as a person turns it (STICKY_AGENT_DECK §4). The deck stands on the records a test sets, as the bridge would send them
// (tests/host/deck_screens_lvgl_test.cpp does the same). It walks each view's object tree and measures what a reviewer otherwise
// judges by eye — the ui-designer judge's measured proxies (plan: a proxy outside its range caps its quality dimension):
//   hierarchy    distinct type sizes on a view (at most 3, TYPOGRAPHY §17.1); each text pair's size ratio (1.0–1.5: the
//                1.0–1.17 of TYPOGRAPHY §17.1 is out of reach on a pixel font, whose smallest step here is 30/20, TYPOGRAPHY
//                §17.3) and weight order (the secondary never heavier, and at most 400 lighter: body 400 under label 700), and
//                that the pair differs by size or weight at all (both TYPOGRAPHY §17.1)
//   spacing      a pair's gap between the two texts' own font boxes (the font's height, no leading) in the range its larger
//                text's size allows (LAYOUT §7.1); the pair's ink gap never more than the ink gap round its group (internal
//                ≤ external, LAYOUT §7.1), ink being the first and last inked rows of a text, or of the words a group holds
//                (of its drawn pixels when it holds none); a lone label between two blocks sits nearer one of them (the
//                nearer gap at most 0.8 of the other — 25 % apart, LAYOUT §7.3); padding, margins and gaps off DESIGN.md's
//                spacing tokens (one-offs, LAYOUT §7.5)
//   balance      distinct left edges of start-aligned words on a view (at most 3, a judgement: the margin, one inset, one nested);
//                words cut off by the box that holds them (none)
//   consistency  across views: a type size and weight that is no DESIGN.md role; the same pair of roles spaced the same on every
//                view, by font box (within spacing.xs); Back in one place on every screen
//   state        every focusable shows a ring when focused; no ring cut off — its outline box, focused and open for editing,
//                inside the glass and what each ancestor lets its children draw (its box, or with LV_OBJ_FLAG_OVERFLOW_VISIBLE
//                its box grown by its ext_draw_size), per side, in px; one ring drawn at once (BYTE-90 ui_probe's RingClip and
//                RingCount, STICKY_DESIGN_TOKENS §9); every disabled control says why in words — inside it, just under
//                it, or in the words it names as its reason (widgets::LinkDisabledReason) (DESIGN → Components)
//   medium       the share of the glass a ring move changes, at most kScanMaxChanged's 15 % (STICKY_DESIGN_TOKENS §5)
// It writes .cache/harness/proxies/ui-designer.json, a PNG of each view to build/host/audit/ and of each ringed stop to
// build/host/audit/rings/ (screen__stop_name.png, for cmp after a refactor). For the ux-designer judge it walks the routes
// the controls push from home's overview — each control pressed as OK presses it, and the screen it opened known by the deck's own
// callbacks on it — and writes the screens opened and the presses to reach each (at most 3 deep) to
// .cache/harness/proxies/ux-designer.json. Every metric names the screens it measured ("screens"), so the wrapper,
// .agents/skills/ui-designer/scripts/screen_audit.py, keeps for a review only the screens the change touched; the program
// itself always measures the whole product ("scope": "product"). Before the screens it measures a fixture — two cards, a
// label over a caption at two known font-box gaps, a ring a box cuts 8 px at the bottom, and a disabled button whose
// reason stands 500 px above it, linked and not, and a padding's room held by a picture, words or nothing (CheckRoomFixture) — and
// stops if a font box, an ink gap, a ring, a reason or a padding's exemption reads wrong; and it
// checks that a swipe begun anywhere on the deck's paged lists — the settings' rows, the Wi-Fi page's facts — turns them both ways
// and presses nothing, and that the needs-you list, which never pages, answers it with the at-end cue.
// Otherwise it reports and never fails: it exits non-zero only when it cannot run, the fixture misreads or a swipe check fails.
// The wrapper builds it alone.
// host-sources: components/ui/ui.cpp components/ui/line_box.cpp components/ui/fonts/bitcount/*.c components/widgets/marks/marks.c components/widgets/src/*.cpp components/widgets/src/internal/*.cpp components/router/router.cpp components/router/overlays.cpp components/router/focus.cpp components/router/touch.cpp components/router/routes.cpp components/router/screen.cpp components/router/status.cpp components/app_hooks/app_hooks.cpp components/app_shell/screen_home.cpp components/mascot_voice/mascot_voice.cpp components/agent_deck/*.cpp components/agent_deck/logo.c tests/host/stubs/wifi_station_fake.cpp tests/host/stubs/net_server_fake.cpp managed_components/espressif__cjson/cJSON/cJSON.c
// Build and run: bash tests/host/run.sh screen_audit

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>

#include "app_hooks.h"
#include "design_tokens.h"
#include "devices.h"
#include "esp_err.h"
#include "lvgl.h"
#include "lvgl_display.h"
#include "power_leave.h"
#include "router/router.h"
#include "ui.h"
#include "uart_line/uart_line.h"
#include "widgets/widgets.h"
#include "src/core/lv_obj_draw_private.h"  // lv_obj_get_ext_draw_size: how far a container lets its children draw
#include "../../components/agent_deck/deck_flow.h"
#include "../../components/agent_deck/deck_mock.h"
#include "../../components/agent_deck/deck_model.h"
#include "../../components/agent_deck/home_screen.h"
#include "../../components/app_shell/screen_home.h"

namespace dt = design_tokens;
namespace deck = agent_deck;

namespace agent_deck {
void Install();  // agent_deck.cpp: claims home and registers the deck's routes in a kBoardUp step
}

// --- What the deck takes from lvgl_display, devices, power_leave and uart_line, which are not linked: a V2.0 on USB, every part
// answering ---------------------------------------------------------------------------------------------------------------------

namespace {
lv_group_t *s_group = nullptr;
lv_indev_t *s_keys = nullptr;
int s_at_ends = 0;  // the at-end cues: a swipe past a list's end says so
// The router's touch read hook, run on every read of the finger as lvgl_display runs it on the board's: a contact drops the ring, and a
// lift off the control it pressed presses nothing (router/touch.cpp).
void (*s_touch_hook)(lv_indev_t *, lv_indev_data_t *) = nullptr;
}  // namespace

namespace lvgl_display {
lv_group_t *Group() { return s_group; }
void ClearGroup()
{
    lv_group_set_editing(s_group, false);
    lv_group_remove_all_objs(s_group);
}
void SetGroup(lv_group_t *group)
{
    if (group == nullptr) {
        return;
    }
    s_group = group;
    lv_indev_set_group(s_keys, group);
    lv_group_set_default(group);
}
void SetBackHandler(void (*)()) {}
void SetKeyReadHook(void (*)(lv_indev_t *, lv_indev_data_t *)) {}
void SetTouchReadHook(void (*hook)(lv_indev_t *, lv_indev_data_t *)) { s_touch_hook = hook; }
void SetPartialCounting(PartialCounting) {}
void NoteTyping() {}
void RequestFull() {}
void Redraw() {}
Stats GetStats() { return {}; }
esp_err_t Pause() { return ESP_OK; }
esp_err_t Resume() { return ESP_OK; }
bool GlassAtRest() { return true; }
int DitherPhase() { return 0; }  // the mascot stands at its place, not drifted: the frames compare across runs
void SetInverted(bool) {}        // the audit reads the glass as black on white
bool Inverted() { return false; }
bool Lock(uint32_t) { return true; }  // one task on the host: the lock is always had
void Unlock() {}
void PlayCue(Cue cue) { s_at_ends += cue == Cue::kAtEnd; }
}  // namespace lvgl_display

// power_leave's sequence is the board's: here the Power button's call does nothing.
namespace power_leave {
void Leave(How, Frame) {}
void LeaveSoon(How, Frame) {}
}  // namespace power_leave

// uart_line drives UART0 on the board; here there is no cable and no bridge, and the deck's kReady steps — the link, the radio, the
// idle — never run.
namespace uart_line {
esp_err_t AddReader(const char *, Reader) { return ESP_OK; }
void SetDefaultReader(Reader) {}
esp_err_t Start() { return ESP_ERR_NOT_SUPPORTED; }
bool WriteLine(const char *, size_t) { return false; }
}  // namespace uart_line

namespace devices {
esp_err_t ReadBattery(Battery *out)
{
    *out = Battery{};
    out->percent = 84;
    return ESP_OK;
}
// Fri 7 Nov 2025, 2:32 PM: the clock every deck screen carries.
esp_err_t ReadLocalTime(std::tm *out)
{
    *out = {};
    out->tm_year = 2025 - 1900;
    out->tm_mon = 10;
    out->tm_mday = 7;
    out->tm_wday = 5;
    out->tm_hour = 14;
    out->tm_min = 32;
    return ESP_OK;
}
void QueueMoment(sound::Moment) {}
void Play(sound::Word) {}
void PlayMusic(sound::Music, int64_t) {}
void StopMusic() {}
void DropMoments() {}
bool s_muted = false;
void SetMuted(bool muted) { s_muted = muted; }
bool Muted() { return s_muted; }
bool UsbPresent() { return true; }
esp_err_t PrepareLightSleep() { return ESP_OK; }
esp_err_t ArmButtonWake() { return ESP_OK; }
void DisarmButtonWake() {}
bool AnyButtonDown() { return false; }
esp_err_t ArmMotionWake() { return ESP_OK; }
bool MotionWoke() { return false; }
void DisarmMotionWake() {}
esp_err_t SetUtc(time_t) { return ESP_OK; }
}  // namespace devices

// Every helper of the audit stays in this anonymous namespace: the deck's own sources are linked into it, and a helper with outside
// linkage that shares a name with one of theirs would be one function to the linker (STICKY_AGENT_DECK §8).
namespace {

// --- The frame: LVGL draws into one L8 buffer the size of the glass, and each drawn area is read as the glass reads it ----------

constexpr int kW = 480, kH = 800;
uint8_t s_l8[kW * kH];
std::vector<uint8_t> s_glass(kW * kH, 1);  // 1 white, 0 black

void Flush(lv_display_t *display, const lv_area_t *a, uint8_t *)
{
    for (int y = std::max<int>(0, a->y1); y <= std::min<int>(kH - 1, a->y2); ++y) {
        for (int x = std::max<int>(0, a->x1); x <= std::min<int>(kW - 1, a->x2); ++x) {
            // The glass's own pixel for the dither: its column is 799 - y, its row x (display.cpp's ToNative).
            s_glass[y * kW + x] = lvgl_display::OneBitWhite(s_l8[y * kW + x], kH - 1 - y, x) ? 1 : 0;
        }
    }
    lv_display_flush_ready(display);
}

uint32_t s_ms = 0;
uint32_t Ticks() { return s_ms; }

// A finger for the swipe check: where it is and whether it is down.
int32_t s_finger_x = 0, s_finger_y = 0;
bool s_finger_down = false;

void Settle()
{
    for (int i = 0; i < 6; ++i) {
        s_ms += 20;
        lv_timer_handler();
    }
    lv_obj_update_layout(lv_screen_active());
}

// Draws the active screen and the top layer in full, and returns the glass.
std::vector<uint8_t> Render()
{
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_refr_now(nullptr);
    return s_glass;
}

// Draws what changed since the last draw, and returns the glass.
std::vector<uint8_t> RenderChanged()
{
    lv_refr_now(nullptr);
    return s_glass;
}

// --- PNG: one bit a pixel, deflate's stored blocks — no library ----------------------------------------------------------

uint32_t Crc(const uint8_t *p, size_t n, uint32_t crc = 0xFFFFFFFFu)
{
    for (size_t i = 0; i < n; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return crc;
}

void Be32(std::vector<uint8_t> &v, uint32_t x)
{
    v.push_back(static_cast<uint8_t>(x >> 24)); v.push_back(static_cast<uint8_t>(x >> 16));
    v.push_back(static_cast<uint8_t>(x >> 8)); v.push_back(static_cast<uint8_t>(x));
}

void Chunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &data)
{
    Be32(out, static_cast<uint32_t>(data.size()));
    std::vector<uint8_t> body(type, type + 4);
    body.insert(body.end(), data.begin(), data.end());
    out.insert(out.end(), body.begin(), body.end());
    Be32(out, ~Crc(body.data(), body.size()));
}

void SavePng(const std::string &path, const std::vector<uint8_t> &glass)
{
    std::vector<uint8_t> raw;
    for (int y = 0; y < kH; ++y) {
        raw.push_back(0);  // no filter
        for (int x = 0; x < kW; x += 8) {
            uint8_t byte = 0;
            for (int b = 0; b < 8; ++b) {
                byte = static_cast<uint8_t>(byte | (glass[y * kW + x + b] << (7 - b)));
            }
            raw.push_back(byte);
        }
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < raw.size(); at += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back(static_cast<uint8_t>(n)); z.push_back(static_cast<uint8_t>(n >> 8));
        z.push_back(static_cast<uint8_t>(~n)); z.push_back(static_cast<uint8_t>(~n >> 8));
        z.insert(z.end(), raw.begin() + static_cast<long>(at), raw.begin() + static_cast<long>(at + n));
    }
    for (uint8_t c : raw) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    Be32(z, (b << 16) | a);
    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    std::vector<uint8_t> ihdr;
    Be32(ihdr, kW); Be32(ihdr, kH);
    ihdr.insert(ihdr.end(), {1, 0, 0, 0, 0});  // one bit, greyscale
    Chunk(png, "IHDR", ihdr);
    Chunk(png, "IDAT", z);
    Chunk(png, "IEND", {});
    if (FILE *f = std::fopen(path.c_str(), "wb")) {
        std::fwrite(png.data(), 1, png.size(), f);
        std::fclose(f);
    }
}

// --- Boxes and what the glass shows of an object ------------------------------------------------------------------------

struct Box {
    int x1 = 0, y1 = 0, x2 = -1, y2 = -1;
    bool Empty() const { return x2 < x1 || y2 < y1; }
    int W() const { return x2 - x1 + 1; }
};

Box Coords(lv_obj_t *o)
{
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    return {a.x1, a.y1, a.x2, a.y2};
}

Box Meet(Box a, Box b)
{
    return {std::max(a.x1, b.x1), std::max(a.y1, b.y1), std::min(a.x2, b.x2), std::min(a.y2, b.y2)};
}

Box Join(Box a, Box b)
{
    if (a.Empty()) return b;
    if (b.Empty()) return a;
    return {std::min(a.x1, b.x1), std::min(a.y1, b.y1), std::max(a.x2, b.x2), std::max(a.y2, b.y2)};
}

bool OverlapX(Box a, Box b) { return std::min(a.x2, b.x2) >= std::max(a.x1, b.x1); }

bool Hidden(lv_obj_t *o)
{
    for (; o != nullptr; o = lv_obj_get_parent(o)) {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
            return true;
        }
    }
    return false;
}

// The part of an object on the glass: its box, cut by every ancestor that clips its children.
Box OnGlass(lv_obj_t *o)
{
    Box b = Meet(Coords(o), {0, 0, kW - 1, kH - 1});
    for (lv_obj_t *p = lv_obj_get_parent(o); p != nullptr && !b.Empty(); p = lv_obj_get_parent(p)) {
        if (!lv_obj_has_flag(p, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) {
            b = Meet(b, Coords(p));
        }
    }
    return b;
}

// The box round the pixels inside `area` where `a` and `b` differ (b empty: round a's black pixels).
Box InkBox(const std::vector<uint8_t> &a, const std::vector<uint8_t> *b, Box area)
{
    Box k{9999, 9999, -1, -1};
    for (int y = area.y1; y <= area.y2; ++y) {
        for (int x = area.x1; x <= area.x2; ++x) {
            const int i = y * kW + x;
            if (b != nullptr ? a[i] != (*b)[i] : a[i] == 0) {
                k.x1 = std::min(k.x1, x); k.y1 = std::min(k.y1, y);
                k.x2 = std::max(k.x2, x); k.y2 = std::max(k.y2, y);
            }
        }
    }
    return k.x2 < 0 ? Box{} : k;
}

int Changed(const std::vector<uint8_t> &a, const std::vector<uint8_t> &b)
{
    int n = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        n += a[i] != b[i];
    }
    return n;
}

// --- Type: which size and weight a label's font is, and its DESIGN.md role -----------------------------------------------

struct Face {
    int size = 0, weight = 0;
};
std::map<const lv_font_t *, Face> s_faces;

void MapFaces()
{
    for (int size : {26, 30, 40, 50, 60, 70, 80, 100, 120, 160}) {
        for (int weight : {400, 600, 700}) {
            if (const lv_font_t *f = ui::Bitcount(static_cast<int16_t>(size), static_cast<int16_t>(weight))) {
                s_faces[f] = {size, weight};
            }
        }
    }
}

std::string RoleOf(Face f)
{
    struct R { int size, weight; const char *name; };
    // The roles as the token header sets them, so a role moved to another face follows.
    static const R kRoles[] = {{dt::kTypographyHero.size_px, dt::kTypographyHero.weight, "hero"},
                               {dt::kTypographyDisplay.size_px, dt::kTypographyDisplay.weight, "display"},
                               {dt::kTypographyHeadline.size_px, dt::kTypographyHeadline.weight, "headline"},
                               {dt::kTypographyBody.size_px, dt::kTypographyBody.weight, "body"},
                               {dt::kTypographyLabel.size_px, dt::kTypographyLabel.weight, "label"},
                               {dt::kTypographyCaption.size_px, dt::kTypographyCaption.weight, "caption"},
                               {dt::kTypographyTitle.size_px, dt::kTypographyTitle.weight, "title"},
                               {dt::kTypographyCaptionStrong.size_px, dt::kTypographyCaptionStrong.weight, "caption-strong"},
                               {dt::kTypographyCaptionRegular.size_px, dt::kTypographyCaptionRegular.weight, "caption-regular"}};
    for (const R &r : kRoles) {
        if (r.size == f.size && r.weight == f.weight) {
            return r.name;
        }
    }
    return "scale-" + std::to_string(f.size) + "-" + std::to_string(f.weight);
}

bool IsRole(Face f) { return RoleOf(f).rfind("scale-", 0) != 0; }

// --- A view's objects, as measured ------------------------------------------------------------------------------------------

struct Node {
    lv_obj_t *obj = nullptr;
    bool text = false;   // a label in a Bitcount face, with words
    Face face;
    std::string words;
    Box glass;           // on the glass
    Box ink;             // a text's ink; anything else, its black pixels
    Box font;            // a text's font box: its lines at the font's own height, no leading
    Box held;            // the ink of every text in it, itself included
};

struct Metric {
    std::string dimension, name;
    double value = 0, lo = 0, hi = 0;
    bool ok = true;
    std::string where;
    std::set<std::string> screens;  // the screens it measured: a review keeps only those its change touched
};

std::vector<Metric> s_metrics;
std::string s_screen;  // the screen being measured: a view's name without its page, " p2"

// A view's screen: "settings p2" is the settings'.
std::string ScreenOf(const std::string &view)
{
    const size_t at = view.rfind(" p");
    const bool page = at != std::string::npos && at + 2 < view.size() &&
                      std::all_of(view.begin() + static_cast<long>(at + 2), view.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
    return page ? view.substr(0, at) : view;
}

std::string Short(const std::string &s)
{
    std::string t = s.substr(0, s.find('\n'));
    return t.size() > 28 ? t.substr(0, 26) + "…" : t;
}

void Add(const std::string &dimension, const std::string &name, double value, double lo, double hi, const std::string &where,
         const std::set<std::string> &screens = {})
{
    Metric m;
    m.dimension = dimension; m.name = name; m.value = value; m.lo = lo; m.hi = hi;
    m.ok = value >= lo - 1e-9 && value <= hi + 1e-9;
    m.where = where;
    m.screens = screens.empty() && !s_screen.empty() ? std::set<std::string>{s_screen} : screens;
    s_metrics.push_back(m);
}

struct View {
    std::string name;
    bool specimen = false;  // the type scale: every size, by design (DESIGN → Exceptions)
    std::vector<uint8_t> frame, bare;  // the glass, and the glass with every text's ink taken away
    std::map<lv_obj_t *, Node> nodes;
    std::vector<lv_obj_t *> order;     // depth first
};

bool IsText(lv_obj_t *o, Face *face)
{
    if (!lv_obj_check_type(o, &lv_label_class)) {
        return false;
    }
    const auto it = s_faces.find(lv_obj_get_style_text_font(o, LV_PART_MAIN));
    const char *t = lv_label_get_text(o);
    if (it == s_faces.end() || t == nullptr) {
        return false;
    }
    bool words = false;
    for (const char *c = t; *c != '\0'; ++c) {
        words = words || (static_cast<unsigned char>(*c) > ' ');
    }
    *face = it->second;
    return words;
}

void Collect(lv_obj_t *o, std::vector<lv_obj_t *> &out)
{
    out.push_back(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) {
        Collect(lv_obj_get_child(o, static_cast<int32_t>(i)), out);
    }
}

std::vector<lv_obj_t *> AllObjects()
{
    std::vector<lv_obj_t *> all;
    Collect(lv_screen_active(), all);
    Collect(lv_layer_top(), all);
    return all;
}

// A label's font box: its content's top to the last line's foot, each line the font's own height — the label's padding (the
// leading ui::FitLineBox adds) left out.
Box FontBox(lv_obj_t *o)
{
    lv_area_t c;
    lv_obj_get_content_coords(o, &c);
    const int32_t h = lv_obj_get_self_height(o);  // a label's: its lines, at the font's height and its line space
    return {c.x1, c.y1, c.x2, std::min<int32_t>(c.y2, c.y1 + h - 1)};
}

// The glass, and the glass with every label's text drawn clear: their difference is each text's ink.
void DrawFrames(View &v)
{
    v.frame = Render();
    std::vector<std::pair<lv_obj_t *, lv_style_value_t>> kept;
    std::vector<lv_obj_t *> labels;
    for (lv_obj_t *o : AllObjects()) {
        if (lv_obj_check_type(o, &lv_label_class)) {
            lv_style_value_t value;
            if (lv_obj_get_local_style_prop(o, LV_STYLE_TEXT_OPA, &value, 0) == LV_STYLE_RES_FOUND) {
                kept.push_back({o, value});
            }
            labels.push_back(o);
            lv_obj_set_style_text_opa(o, LV_OPA_TRANSP, 0);
        }
    }
    v.bare = Render();
    for (lv_obj_t *o : labels) {
        lv_obj_remove_local_style_prop(o, LV_STYLE_TEXT_OPA, 0);
    }
    for (const auto &k : kept) {
        lv_obj_set_local_style_prop(k.first, LV_STYLE_TEXT_OPA, k.second, 0);
    }
    Render();
}

// An overlay — a floating child of the screen, as a dialog's catcher, or anything on the top layer — draws over the page:
// its opaque surfaces, with where each stands in the drawing order.
std::vector<std::pair<size_t, Box>> Covers(const std::vector<lv_obj_t *> &all)
{
    std::vector<std::pair<size_t, Box>> covers;
    for (size_t i = 0; i < all.size(); ++i) {
        bool overlay = false;
        for (lv_obj_t *p = all[i]; p != nullptr && !overlay; p = lv_obj_get_parent(p)) {
            lv_obj_t *up = lv_obj_get_parent(p);
            overlay = (up == lv_layer_top()) || (up == lv_screen_active() && lv_obj_has_flag(p, LV_OBJ_FLAG_FLOATING));
        }
        if (overlay && !Hidden(all[i]) && lv_obj_get_style_bg_opa(all[i], LV_PART_MAIN) >= LV_OPA_COVER) covers.push_back({i, OnGlass(all[i])});
    }
    return covers;
}

// Whether an overlay drawn after the object, and not its own ancestor, covers it: its ink there is the overlay's.
bool Covered(const std::vector<lv_obj_t *> &all, const std::vector<std::pair<size_t, Box>> &covers, size_t i, Box glass)
{
    for (const auto &[at, box] : covers) {
        bool under = at > i;
        for (lv_obj_t *c = all[at]; c != nullptr && under; c = lv_obj_get_parent(c)) under = c != all[i];
        if (under && !Meet(glass, box).Empty()) return true;
    }
    return false;
}

// One object as the glass shows it: its box, and a text's words, font box and ink, or anything else's black pixels.
Node MeasureNode(const View &v, lv_obj_t *o)
{
    Node n;
    n.obj = o;
    n.glass = OnGlass(o);
    n.text = IsText(o, &n.face);
    if (n.text) {
        n.words = lv_label_get_text(o);
        n.font = FontBox(o);
        n.ink = InkBox(v.frame, &v.bare, n.glass);
        n.text = !n.ink.Empty();  // drawn under something, or clear
    } else {
        n.ink = InkBox(v.frame, nullptr, n.glass);
    }
    return n;
}

void Capture(View &v)
{
    DrawFrames(v);
    v.order.clear();
    v.nodes.clear();
    const std::vector<lv_obj_t *> all = AllObjects();
    const std::vector<std::pair<size_t, Box>> covers = Covers(all);
    for (size_t i = 0; i < all.size(); ++i) {
        const Box glass = OnGlass(all[i]);
        if (Hidden(all[i]) || glass.Empty() || Covered(all, covers, i, glass)) continue;
        v.nodes[all[i]] = MeasureNode(v, all[i]);
        v.order.push_back(all[i]);
    }
    for (lv_obj_t *o : v.order) {  // each object holds the ink of every text in it
        const Node &n = v.nodes[o];
        if (!n.text) continue;
        for (lv_obj_t *p = o; p != nullptr; p = lv_obj_get_parent(p)) {
            const auto it = v.nodes.find(p);
            if (it != v.nodes.end()) it->second.held = Join(it->second.held, n.ink);
        }
    }
}

// What a group shows for spacing: the ink of the words it holds, or its drawn pixels when it holds none (LAYOUT §7.1).
Box GroupInk(const Node &n) { return n.held.Empty() ? n.ink : n.held; }

// A dialog's box: a surface that floats (ui::AddOffset at Elevation::kFloating). Its title is a modal's, which stands alone.
lv_event_cb_t s_offset_cb = nullptr;
void FindOffsetCb()
{
    lv_obj_t *probe = lv_obj_create(lv_screen_active());
    ui::AddOffset(probe, ui::Elevation::kFloating, ui::OffsetSide::kBottomRight);
    if (lv_obj_get_event_count(probe) > 0) s_offset_cb = lv_event_dsc_get_cb(lv_obj_get_event_dsc(probe, 0));
    lv_obj_delete(probe);
}

bool Floating(lv_obj_t *o)
{
    for (uint32_t i = 0; s_offset_cb != nullptr && i < lv_obj_get_event_count(o); ++i) {
        lv_event_dsc_t *dsc = lv_obj_get_event_dsc(o, i);
        const uintptr_t packed = reinterpret_cast<uintptr_t>(lv_event_dsc_get_user_data(dsc));
        if (lv_event_dsc_get_cb(dsc) == s_offset_cb && (packed & 0xFF) == static_cast<uint8_t>(ui::Elevation::kFloating)) return true;
    }
    return false;
}

// The pair gap a pair's larger text allows, between the two font boxes: about 0.3–0.5 em of the larger text, rounded to the
// spacing scale, never under 8 (LAYOUT §7.1); a modal's title over its message up to spacing.xl, as it stands alone. LAYOUT
// sets no numbers, so these are the approved pair tokens — pair-sm 8, pair-md 16, pair-lg 24, pair-xl 32 — on the scale's
// steps until the token header names them.
struct PairRange {
    int lo, hi;
    const char *tokens;
};

PairRange PairRangeFor(int larger, bool modal)
{
    PairRange r = larger <= 20   ? PairRange{dt::kSpacingSm, dt::kSpacingSm, "pair-sm"}
                  : larger <= 30 ? PairRange{dt::kSpacingSm, dt::kSpacingMd, "pair-sm to pair-md"}
                  : larger <= 40 ? PairRange{dt::kSpacingMd, dt::kSpacingMd, "pair-md"}
                                 : PairRange{dt::kSpacingLg, dt::kSpacingLg, "pair-lg"};
    if (modal && r.hi < dt::kSpacingXl) {
        r.hi = dt::kSpacingXl;
        r.tokens = r.lo == dt::kSpacingSm ? "pair-sm to pair-xl" : "pair-md to pair-xl";
    }
    return r;
}

const Node *Seen(const View &v, lv_obj_t *o)
{
    const auto it = v.nodes.find(o);
    return it == v.nodes.end() || it->second.ink.Empty() ? nullptr : &it->second;
}

// The children of `o` the glass shows, in order, laid out (no floating one).
std::vector<const Node *> Kids(const View &v, lv_obj_t *o)
{
    std::vector<const Node *> kids;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) {
        lv_obj_t *c = lv_obj_get_child(o, static_cast<int32_t>(i));
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_FLOATING)) {
            continue;
        }
        if (const Node *n = Seen(v, c)) {
            kids.push_back(n);
        }
    }
    return kids;
}

// The first words in an object, to name it in a finding.
std::string Name(lv_obj_t *o)
{
    std::vector<lv_obj_t *> all;
    Collect(o, all);
    for (lv_obj_t *c : all) {
        Face f;
        if (IsText(c, &f)) {
            return "'" + Short(lv_label_get_text(c)) + "'";
        }
    }
    const Box b = Coords(o);
    return std::string(lv_obj_check_type(o, &lv_button_class) ? "a button" : "an object") + " at " + std::to_string(b.x1) + ", " +
           std::to_string(b.y1);
}

// A screen-level object — the screen, the top layer, or a column directly on either: what holds blocks, not a component.
bool PageLevel(lv_obj_t *o)
{
    lv_obj_t *p = lv_obj_get_parent(o);
    return p == nullptr || lv_obj_get_parent(p) == nullptr || lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

int GapBetween(Box above, Box below) { return below.y1 - above.y2 - 1; }

std::string Join(const std::vector<std::string> &items, size_t most = 3)
{
    std::string s;
    for (size_t i = 0; i < items.size() && i < most; ++i) {
        s += (i ? "; " : "") + items[i];
    }
    if (items.size() > most) {
        s += "; +" + std::to_string(items.size() - most) + " more";
    }
    return s;
}

// --- The checks of one view ---------------------------------------------------------------------------------------------------

struct PairSeen {
    std::string roles;
    int gap;  // between the font boxes
};
std::vector<std::pair<std::string, PairSeen>> s_pairs_seen;  // view, pair — for the spread across views
std::map<std::string, std::string> s_off_role;                 // "size/weight in view" -> its screen

void CheckType(View &v)
{
    std::set<int> sizes;
    std::vector<std::string> named;
    for (lv_obj_t *o : v.order) {
        const Node &n = v.nodes[o];
        if (!n.text) continue;
        if (!IsRole(n.face) && !v.specimen) {
            s_off_role.emplace(RoleOf(n.face) + " '" + Short(n.words) + "' in " + v.name, ScreenOf(v.name));
        }
        if (sizes.insert(n.face.size).second) {
            named.push_back(std::to_string(n.face.size) + " px '" + Short(n.words) + "'");
        }
    }
    if (!v.specimen && !sizes.empty()) {
        Add("hierarchy", "type sizes on the view", static_cast<double>(sizes.size()), 1, 3, v.name + ": " + Join(named, 4));
    }
}

// A pair: two texts one over the other in one component (not the page's own column). Its gap is glued — set between the
// font boxes, in its larger text's range, and checked by ink; the ink gap round the component, or round the two texts where
// the component holds more, is spaced, and never less than the pair's (LAYOUT §7.1).
struct PairWorst {
    double ratio = 0, order = -1000, contrast = 1, glue = 0;
    std::string ratio_at, order_at, contrast_at, glue_at;
    bool glue_seen = false;
};
struct BoxWorst {
    int gap = 0, off = -1;
    PairRange range{};
    std::string at;
};
struct PairFindings {
    std::map<std::string, PairWorst> worst;    // by roles
    std::map<std::string, BoxWorst> box_worst;  // by roles, a modal's title apart
};

// The pair's type: its size ratio, the secondary never heavier, and a difference by size or weight at all.
void NoteType(PairWorst &w, const Node &a, const Node &b, const std::string &at)
{
    const double ratio = static_cast<double>(std::max(a.face.size, b.face.size)) / std::min(a.face.size, b.face.size);
    if (ratio > w.ratio) { w.ratio = ratio; w.ratio_at = at; }
    // The primary is the larger text, or the upper of two the same size: a key over its value, an eyebrow over its
    // items, gives way by size, and must not then stand heavier (TYPOGRAPHY §17.2).
    const Node &primary = a.face.size >= b.face.size ? a : b, &secondary = &primary == &a ? b : a;
    const double order = secondary.face.weight - primary.face.weight;
    if (order > w.order) { w.order = order; w.order_at = at; }
    const double contrast = (a.face.size != b.face.size || a.face.weight != b.face.weight) ? 1 : 0;
    if (contrast < w.contrast || w.contrast_at.empty()) { w.contrast = contrast; w.contrast_at = at; }
}

// The gap from a group's box to the blocks beside it in `around`, the nearer one; 1 << 20 when nothing is above or below.
// `beside` counts a block above or below that shares no column with the group.
int GapAround(const std::vector<const Node *> &around, size_t first, size_t last, Box group, bool beside = false)
{
    int gap = 1 << 20;
    if (first > 0) {
        const Box prev = GroupInk(*around[first - 1]);
        if (!prev.Empty() && prev.y2 < group.y1 && (beside || OverlapX(prev, group))) gap = std::min(gap, GapBetween(prev, group));
    }
    if (last + 1 < around.size()) {
        const Box next = GroupInk(*around[last + 1]);
        if (!next.Empty() && next.y1 > group.y2 && (beside || OverlapX(next, group))) gap = std::min(gap, GapBetween(group, next));
    }
    return gap;
}

// The ink gap round the pair's group: the component when it holds only the pair, lifted while its parent holds only it;
// else the two texts among the component's other children, or the component among its own neighbours.
int GroupGap(View &v, lv_obj_t *p, const std::vector<const Node *> &kids, size_t i)
{
    const Node &a = *kids[i], &b = *kids[i + 1];
    if (kids.size() == 2) {
        lv_obj_t *unit = p;
        while (!PageLevel(unit) && Kids(v, lv_obj_get_parent(unit)).size() == 1) unit = lv_obj_get_parent(unit);
        const std::vector<const Node *> around = Kids(v, lv_obj_get_parent(unit));
        size_t at = 0;
        for (size_t k = 0; k < around.size(); ++k) if (around[k]->obj == unit) at = k;
        return GapAround(around, at, at, GroupInk(v.nodes[unit]));
    }
    int gap = GapAround(kids, i, i + 1, Join(a.ink, b.ink));
    if (gap == (1 << 20) && !PageLevel(p)) {
        // The two texts share the component with something beside them: the component's own neighbours space it.
        const std::vector<const Node *> outer = Kids(v, lv_obj_get_parent(p));
        for (size_t k = 0; k < outer.size(); ++k) {
            if (outer[k]->obj == p) gap = std::min(gap, GapAround(outer, k, k, GroupInk(v.nodes[p]), true));
        }
    }
    return gap;
}

// One pair, `kids[i]` over `kids[i + 1]` in `p`: its type, its gap by font box against its range, its gap against its
// group's, and the gap kept for the spread across views.
void NotePair(View &v, lv_obj_t *p, const std::vector<const Node *> &kids, size_t i, PairFindings &found)
{
    const Node &a = *kids[i], &b = *kids[i + 1];
    const std::string roles = RoleOf(a.face) + "/" + RoleOf(b.face);
    const std::string at = "'" + Short(a.words) + "' over '" + Short(b.words) + "'";
    PairWorst &w = found.worst[roles];
    NoteType(w, a, b, at);
    // The pair's gap by font box against its larger text's range: the worst outside, else the first seen.
    const int pair_gap = GapBetween(a.ink, b.ink);
    const int box_gap = GapBetween(a.font, b.font);
    const bool modal = i == 0 && Floating(p);
    const PairRange range = PairRangeFor(std::max(a.face.size, b.face.size), modal);
    const int off = box_gap < range.lo ? range.lo - box_gap : box_gap > range.hi ? box_gap - range.hi : 0;
    BoxWorst &bw = found.box_worst[roles + (modal ? " in a modal" : "")];
    if (off > bw.off) {
        bw = {box_gap, off, range, at + ": " + std::to_string(box_gap) + " px by font box, " + std::to_string(pair_gap) + " px by ink"};
    }
    // A title over a wrapped text may take a step more than a label over its one line (LAYOUT §7.1): spread apart.
    const bool wrapped = b.font.y2 - b.font.y1 + 1 > lv_font_get_line_height(lv_obj_get_style_text_font(b.obj, LV_PART_MAIN));
    if (!v.specimen) s_pairs_seen.push_back({v.name, {roles + (modal ? " in a modal" : "") + (wrapped ? " over wrapped lines" : ""), box_gap}});
    const int group_gap = GroupGap(v, p, kids, i);
    if (group_gap != (1 << 20) && group_gap > 0) {
        const double glue = static_cast<double>(pair_gap) / group_gap;
        if (!w.glue_seen || glue > w.glue) {
            w.glue = glue; w.glue_seen = true;
            w.glue_at = at + ": " + std::to_string(pair_gap) + " px inside, " + std::to_string(group_gap) + " px round, by ink";
        }
    }
}

void CheckPairs(View &v)
{
    PairFindings found;
    for (lv_obj_t *p : v.order) {
        if (PageLevel(p) || v.nodes[p].text) continue;
        const std::vector<const Node *> kids = Kids(v, p);
        for (size_t i = 0; i + 1 < kids.size(); ++i) {
            const Node &a = *kids[i], &b = *kids[i + 1];
            if (a.text && b.text && b.ink.y1 > a.ink.y2 && OverlapX(a.glass, b.glass)) NotePair(v, p, kids, i, found);
        }
    }
    if (v.specimen) return;
    for (const auto &[roles, w] : found.worst) {
        Add("hierarchy", "pair size ratio " + roles, w.ratio, 1.0, 1.5, v.name + ": " + w.ratio_at);
        Add("hierarchy", "pair weight order " + roles + " (secondary − primary)", w.order, -400, 0, v.name + ": " + w.order_at);
        Add("hierarchy", "pair differs by size or weight " + roles, w.contrast, 1, 1, v.name + ": " + w.contrast_at);
        if (w.glue_seen) Add("spacing", "pair gap / group gap by ink " + roles, w.glue, 0, 1, v.name + ": " + w.glue_at);
    }
    for (const auto &[key, bw] : found.box_worst) {
        Add("spacing", "pair gap by font box " + key + " (" + bw.range.tokens + ")", bw.gap, bw.range.lo, bw.range.hi,
            v.name + ": " + bw.at);
    }
}

// A label alone between two blocks in a column belongs to the nearer: the two gaps 25 % apart at least.
void CheckProximity(View &v)
{
    double worst = -1;
    std::vector<std::string> where;
    for (lv_obj_t *p : v.order) {
        if (v.nodes[p].text) continue;
        const lv_flex_flow_t flow = lv_obj_get_style_flex_flow(p, LV_PART_MAIN);
        if (lv_obj_get_style_layout(p, LV_PART_MAIN) != LV_LAYOUT_FLEX || (flow != LV_FLEX_FLOW_COLUMN && flow != LV_FLEX_FLOW_COLUMN_WRAP)) continue;
        const std::vector<const Node *> kids = Kids(v, p);
        for (size_t i = 1; i + 1 < kids.size(); ++i) {
            const Node &prev = *kids[i - 1], &l = *kids[i], &next = *kids[i + 1];
            if (!l.text || prev.text || next.text) continue;
            const int above = GapBetween(prev.ink, l.ink), below = GapBetween(l.ink, next.ink);
            if (above <= 0 || below <= 0) continue;
            const double r = static_cast<double>(std::min(above, below)) / std::max(above, below);
            if (r > 0.8) where.push_back("'" + Short(l.words) + "' " + std::to_string(above) + " px below a block, " + std::to_string(below) + " px above the next");
            worst = std::max(worst, r);
        }
    }
    if (worst >= 0) {
        Add("spacing", "lone label nearer one neighbour (nearer gap / farther)", worst, 0, 0.8,
            v.name + ": " + (where.empty() ? std::string("every lone label sits nearer one block") : Join(where)));
    }
}

// Padding, margins and gaps from DESIGN.md's spacing tokens only: the ladder, and the named component spacings.
bool OnScale(int px)
{
    static const std::set<int> kScale = {0, dt::kSpacingXs, dt::kSpacingSm, dt::kSpacingMd, dt::kSpacingLg, dt::kSpacingXl,
                                         dt::kSpacing2xl, dt::kSpacingEdge, dt::kSpacingFocusOffset, dt::kSpacingCardInset,
                                         dt::kSpacingKeyGap, dt::kSpacingStepGap, dt::kSpacingOverlayOffset,
                                         dt::kSpacingListRowHeight};  // the status band reserves this much (DESIGN → Layout → Regions)
    return px <= dt::kSpacingStrokeDefault || kScale.count(px) != 0;  // 3 px and under: a stroke's detail, not spacing
}

// The leading a block brings to the gap at its top or bottom edge: a text's own line box padding, or, for a bare container whose
// first or last words stand on that edge, those words' — so a gap is read between font boxes, as DESIGN measures a pair, whether
// the words stand alone or as a group's edge (deck_ui.h StandUnder).
int EdgeLead(lv_obj_t *o, bool bottom)
{
    if (lv_obj_check_type(o, &lv_label_class)) {
        return bottom ? lv_obj_get_style_pad_bottom(o, LV_PART_MAIN) : lv_obj_get_style_pad_top(o, LV_PART_MAIN);
    }
    if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) != LV_OPA_TRANSP || lv_obj_get_style_border_width(o, LV_PART_MAIN) != 0 ||
        (bottom ? lv_obj_get_style_pad_bottom(o, LV_PART_MAIN) : lv_obj_get_style_pad_top(o, LV_PART_MAIN)) != 0) {
        return 0;
    }
    const uint32_t n = lv_obj_get_child_count(o);
    if (n == 0) return 0;
    lv_obj_t *edge = lv_obj_get_child(o, bottom ? static_cast<int32_t>(n - 1) : 0);
    const Box ob = Coords(o), eb = Coords(edge);
    return (bottom ? eb.y2 == ob.y2 : eb.y1 == ob.y1) ? EdgeLead(edge, bottom) : 0;
}

// Whether a box's padding on side `s` (top, bottom, left, right) is room held for something that stands in it: an object outside
// the box's own tree — an avatar on a layer of its own over a row — wholly inside that strip, its two gaps to the strip's ends on
// the scale. The padding is then the object's width plus two spaced gaps, not one spacing value. Only a picture holds room: an
// object with no words in it that takes no press, so a stray label or control never excuses an off-scale padding.
bool Picture(lv_obj_t *k)
{
    if (lv_obj_check_type(k, &lv_label_class) || lv_obj_has_flag(k, LV_OBJ_FLAG_CLICKABLE)) return false;
    for (uint32_t i = 0; i < lv_obj_get_child_count(k); ++i) {
        if (!Picture(lv_obj_get_child(k, static_cast<int32_t>(i)))) return false;
    }
    return true;
}

bool HoldsRoom(const View &v, lv_obj_t *o, int s, int pad)
{
    const Box box = Coords(o);
    const bool across = s >= 2;  // left or right: the strip runs down the box's height
    const int lo = s == 0 ? box.y1 : s == 1 ? box.y2 + 1 - pad : s == 2 ? box.x1 : box.x2 + 1 - pad;
    const int hi = lo + pad;  // one past the strip
    for (lv_obj_t *k : v.order) {
        if (k == o || Hidden(k)) continue;
        bool inside_tree = false;
        for (lv_obj_t *p = k; p != nullptr && !inside_tree; p = lv_obj_get_parent(p)) inside_tree = p == o;
        bool holds_tree = false;
        for (lv_obj_t *p = o; p != nullptr && !holds_tree; p = lv_obj_get_parent(p)) holds_tree = p == k;
        if (inside_tree || holds_tree || !Picture(k)) continue;
        const Box b = Coords(k);
        const int a1 = across ? b.x1 : b.y1, a2 = across ? b.x2 : b.y2;      // along the padding's depth
        const int c1 = across ? b.y1 : b.x1, c2 = across ? b.y2 : b.x2;      // along the strip
        const int s1 = across ? box.y1 : box.x1, s2 = across ? box.y2 : box.x2;
        if (a1 >= lo && a2 < hi && c1 >= s1 && c2 <= s2 && a1 > lo && a2 + 1 < hi && OnScale(a1 - lo) && OnScale(hi - (a2 + 1))) {
            return true;
        }
    }
    return false;
}

// One box's paddings and margins against the scale, each off-scale value told to `note` (CheckOneOffs).
template <typename Note>
void NoteInsets(const View &v, lv_obj_t *o, const std::vector<const Node *> &kids, Note &note)
{
    const bool label = lv_obj_check_type(o, &lv_label_class);
    const int border = lv_obj_get_style_border_width(o, LV_PART_MAIN);
    const bool room = lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    const int pads[4] = {lv_obj_get_style_pad_top(o, LV_PART_MAIN), lv_obj_get_style_pad_bottom(o, LV_PART_MAIN),
                         lv_obj_get_style_pad_left(o, LV_PART_MAIN), lv_obj_get_style_pad_right(o, LV_PART_MAIN)};
    static const char *const kSides[4] = {"padding top", "padding bottom", "padding left", "padding right"};
    const lv_border_side_t sides = lv_obj_get_style_border_side(o, LV_PART_MAIN);
    static const lv_border_side_t kSideBits[4] = {LV_BORDER_SIDE_TOP, LV_BORDER_SIDE_BOTTOM, LV_BORDER_SIDE_LEFT, LV_BORDER_SIDE_RIGHT};
    for (int s = 0; s < 4; ++s) {
        if (label ? pads[s] > dt::kSpacingSm : (!kids.empty() && pads[s] > 0 && !(room && pads[s] > dt::kSpacingTarget))) {
            // A label's padding up to 8 is its line box's leading (ui::FitLineBox). A box's inset is on the scale as its
            // padding or as the padding with the stroke it sits inside (13 inside a 3 px edge is the 16 the eye sees).
            // The content of a band that scrolls, padded past a footer's height, is placement — the room a paged band's last
            // page needs to stand at its top — as a gap past it is below; and a padding that holds an object outside the box
            // is that object's room (HoldsRoom).
            lv_obj_t *holder = lv_obj_get_parent(o);
            const bool in_band = holder != nullptr && lv_obj_get_parent(holder) != nullptr &&  // a band, never a screen
                                 lv_obj_has_flag(holder, LV_OBJ_FLAG_SCROLLABLE);
            if (!label && ((in_band && pads[s] > dt::kSpacingFooter) || HoldsRoom(v, o, s, pads[s]))) continue;
            note(pads[s], kSides[s], o, (sides & kSideBits[s]) != 0 ? border : 0);
        }
    }
    const int margins[4] = {lv_obj_get_style_margin_top(o, LV_PART_MAIN), lv_obj_get_style_margin_bottom(o, LV_PART_MAIN),
                            lv_obj_get_style_margin_left(o, LV_PART_MAIN), lv_obj_get_style_margin_right(o, LV_PART_MAIN)};
    static const char *const kMargins[4] = {"margin top", "margin bottom", "margin left", "margin right"};
    // A top margin under a sibling is read with the leading between the two, as the gap it makes between font boxes.
    lv_obj_t *parent = lv_obj_get_parent(o);
    const int32_t index = parent != nullptr ? lv_obj_get_index(o) : 0;
    const int over = index > 0 ? EdgeLead(lv_obj_get_child(parent, index - 1), true) : 0, under = EdgeLead(o, false);
    const int lead_above = over > 0 && under > 0 ? over + under : 0;  // words over words only
    for (int s = 0; s < 4; ++s) {
        if (margins[s] != 0) note(margins[s], kMargins[s], o, s == 0 ? lead_above : 0);
    }
}

void CheckOneOffs(View &v)
{
    std::map<std::string, std::string> found;  // "28 px gap" -> where
    auto note = [&](int px, const std::string &what, lv_obj_t *o, int edge = 0) {
        if (OnScale(px) || (edge > 0 && OnScale(px + edge))) return;
        const std::string key = std::to_string(px) + " px " + what;
        if (!found.count(key)) found[key] = key + " at " + Name(o);
    };
    for (lv_obj_t *o : v.order) {
        const std::vector<const Node *> kids = Kids(v, o);
        NoteInsets(v, o, kids, note);
        if (lv_obj_get_style_layout(o, LV_PART_MAIN) != LV_LAYOUT_FLEX || kids.size() < 2) continue;
        const lv_flex_flow_t flow = lv_obj_get_style_flex_flow(o, LV_PART_MAIN);
        const bool column = flow == LV_FLEX_FLOW_COLUMN || flow == LV_FLEX_FLOW_COLUMN_WRAP;
        note(column ? lv_obj_get_style_pad_row(o, LV_PART_MAIN) : lv_obj_get_style_pad_column(o, LV_PART_MAIN),
             column ? "row gap" : "column gap", o);
        for (size_t i = 0; i + 1 < kids.size(); ++i) {
            const Box a = Coords(kids[i]->obj), b = Coords(kids[i + 1]->obj);
            const int gap = column ? b.y1 - a.y2 - 1 : b.x1 - a.x2 - 1;
            // Past a footer's height a gap is placement — a sheet set at the glass's foot — not spacing between blocks.
            if (gap > 0 && gap <= dt::kSpacingFooter && (column ? b.y1 > a.y2 : b.x1 > a.x2)) {
                // Two texts stand apart between their own font boxes, so the leading their line boxes add between them is no part of the gap
                // (LAYOUT §7.1; the same leading a label's padding is, above).
                const int over = column ? EdgeLead(kids[i]->obj, true) : 0, under = column ? EdgeLead(kids[i + 1]->obj, false) : 0;
                const int lead = over > 0 && under > 0 ? over + under : 0;  // words over words only
                note(gap + lead, column ? "between blocks, above" : "between blocks, before", kids[i + 1]->obj);
            }
        }
    }
    std::vector<std::string> where;
    for (const auto &f : found) where.push_back(f.second);
    Add("spacing", "spacing values off the token scale", static_cast<double>(found.size()), 0, 0,
        v.name + ": " + (where.empty() ? std::string("none") : Join(where, 4)));
}

// Where start-aligned words begin: a label at its parent's content edge, not centred and not set to the right.
void CheckLeftEdges(View &v)
{
    if (v.specimen) return;
    std::vector<int> lefts;
    std::map<int, std::string> first;
    for (lv_obj_t *o : v.order) {
        const Node &n = v.nodes[o];
        if (!n.text) continue;
        const lv_text_align_t align = lv_obj_get_style_text_align(o, LV_PART_MAIN);
        if (align == LV_TEXT_ALIGN_CENTER || align == LV_TEXT_ALIGN_RIGHT) continue;
        lv_obj_t *p = lv_obj_get_parent(o);
        if (lv_obj_check_type(p, &lv_button_class) || lv_obj_get_style_width(p, LV_PART_MAIN) == LV_SIZE_CONTENT) {
            continue;  // a box that hugs its words — a compact button, a chip — gives them no edge to align
        }
        const int content_left = Coords(p).x1 + lv_obj_get_style_pad_left(p, LV_PART_MAIN) + lv_obj_get_style_border_width(p, LV_PART_MAIN);
        if (Coords(o).x1 - content_left > 3) continue;  // placed off the content edge: centred, or after a mark
        lefts.push_back(n.ink.x1);
        if (!first.count(n.ink.x1)) first[n.ink.x1] = "'" + Short(n.words) + "'";
    }
    if (lefts.empty()) return;
    std::sort(lefts.begin(), lefts.end());
    std::vector<std::string> edges;
    int last = -100;
    for (int x : lefts) {
        if (x - last > 3) edges.push_back(std::to_string(x) + " px " + first[x]);  // 3 px: a glyph's own bearing — Bitcount's cell at 30 px, where an I stands one cell in
        last = x;
    }
    Add("balance", "left edges of start-aligned words", static_cast<double>(edges.size()), 1, 3, v.name + ": " + Join(edges, 6));
}

// Words wider than the box that holds them are cut at its edge: a button's label past its sides. A page or a pager that
// scrolls them out of view is not a cut.
void CheckCut(View &v)
{
    std::vector<std::string> cut;
    for (lv_obj_t *o : v.order) {
        const Node &n = v.nodes[o];
        if (!n.text) continue;
        const Box whole = Coords(o);
        if (whole.x1 >= n.glass.x1 && whole.x2 <= n.glass.x2) continue;
        bool scrolled = false;
        for (lv_obj_t *p = lv_obj_get_parent(o); p != nullptr && !scrolled; p = lv_obj_get_parent(p)) {
            scrolled = lv_obj_has_flag(p, LV_OBJ_FLAG_SCROLLABLE) && (lv_obj_get_scroll_left(p) > 0 || lv_obj_get_scroll_right(p) > 0);
        }
        if (whole.x1 < 0 || whole.x2 >= kW || scrolled) continue;
        cut.push_back("'" + Short(n.words) + "' " + std::to_string(whole.W()) + " px in " + std::to_string(n.glass.W()));
    }
    Add("balance", "words cut off by their box", static_cast<double>(cut.size()), 0, 0,
        v.name + ": " + (cut.empty() ? std::string("none") : Join(cut)));
}

// The words a control names as why it is disabled (widgets::LinkDisabledReason), when they stand on this view.
bool LinkedReasonShown(View &v, lv_obj_t *control)
{
    lv_obj_t *reason = widgets::DisabledReason(control);
    const auto it = reason != nullptr ? v.nodes.find(reason) : v.nodes.end();
    return it != v.nodes.end() && it->second.text && !it->second.ink.Empty();
}

// Every disabled control says why in words: a second text inside it, a text just under it, or the words it names as its
// reason wherever they stand on the view — the keyboard's count line, above its footer (DESIGN → Components).
void CheckDisabled(View &v)
{
    std::vector<std::string> silent;
    int count = 0;
    for (lv_obj_t *o : v.order) {
        if (!lv_obj_has_state(o, LV_STATE_DISABLED) || lv_obj_check_type(o, &lv_label_class)) continue;
        lv_obj_t *p = lv_obj_get_parent(o);
        if (p != nullptr && lv_obj_has_state(p, LV_STATE_DISABLED)) continue;  // the outermost disabled object speaks for it
        // The control's row speaks for it when the control is the row's one control: a checkbox row's box, a toggle row's
        // switch.
        lv_obj_t *host = o;
        if (p != nullptr && !PageLevel(p)) {
            std::vector<lv_obj_t *> in_row;
            Collect(p, in_row);
            int controls = 0;
            for (lv_obj_t *c : in_row) controls += lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE) && !lv_obj_check_type(c, &lv_label_class);
            if (controls <= 1 + lv_obj_has_flag(p, LV_OBJ_FLAG_CLICKABLE)) host = p;
        }
        const Box box = v.nodes.count(host) ? v.nodes[host].glass : v.nodes[o].glass;
        // Where the reason would stand is off this view (the page scrolls on): the next view sees it.
        lv_obj_t *page = host;
        while (page != nullptr && !(lv_obj_has_flag(page, LV_OBJ_FLAG_SCROLLABLE) && PageLevel(page))) page = lv_obj_get_parent(page);
        if (Coords(host).y2 != box.y2 || (page != nullptr && box.y2 + dt::kSpacingXl > OnGlass(page).y2)) continue;
        ++count;
        std::vector<lv_obj_t *> inside;
        Collect(host, inside);
        int texts = 0;
        for (lv_obj_t *c : inside) texts += v.nodes.count(c) && v.nodes[c].text;
        bool told = texts >= 2 || LinkedReasonShown(v, o) || (host != o && LinkedReasonShown(v, host));
        for (lv_obj_t *c : v.order) {
            const Node &n = v.nodes[c];
            if (told || !n.text || std::find(inside.begin(), inside.end(), c) != inside.end()) continue;
            told = n.ink.y1 > box.y2 - 4 && n.ink.y1 - box.y2 <= dt::kSpacingXl && OverlapX(n.glass, box);
        }
        if (!told) silent.push_back(Name(o));
    }
    if (count > 0) {
        Add("state", "disabled controls with no reason in words", static_cast<double>(silent.size()), 0, 0,
            v.name + ": " + (silent.empty() ? std::to_string(count) + " disabled, each with its reason" : Join(silent, 4)));
    }
}

std::vector<lv_obj_t *> Focusables()
{
    std::vector<lv_obj_t *> out;
    lv_group_t *g = lvgl_display::Group();
    if (g == nullptr) return out;
    for (uint32_t i = 0; i < lv_group_get_obj_count(g); ++i) {
        lv_obj_t *o = lv_group_get_obj_by_index(g, i);
        if (!Hidden(o) && !lv_obj_has_state(o, LV_STATE_DISABLED)) out.push_back(o);
    }
    return out;
}

void Ring(lv_obj_t *o, bool on)
{
    if (on) {
        lv_group_focus_obj(o);
        lv_obj_add_state(o, LV_STATE_FOCUS_KEY);
    } else {
        lv_obj_remove_state(o, LV_STATE_FOCUS_KEY);
    }
    lv_obj_update_layout(lv_screen_active());
}

// The share of the glass the first ring move on the view changes: DOWN from the first control in view to the next.
void CheckRingMove(View &v)
{
    std::vector<lv_obj_t *> in_view;
    for (lv_obj_t *o : Focusables()) {
        const Box whole = Coords(o), seen = OnGlass(o);
        if (v.nodes.count(o) && whole.y1 == seen.y1 && whole.y2 == seen.y2) in_view.push_back(o);  // wholly in view: no scroll
    }
    if (in_view.size() < 2) return;
    lv_obj_t *scroller = nullptr;
    for (lv_obj_t *p = lv_obj_get_parent(in_view[0]); p != nullptr && scroller == nullptr; p = lv_obj_get_parent(p)) {
        if (lv_obj_has_flag(p, LV_OBJ_FLAG_SCROLLABLE) && PageLevel(p)) scroller = p;
    }
    const int32_t y = scroller != nullptr ? lv_obj_get_scroll_y(scroller) : 0;
    Ring(in_view[0], true);
    const std::vector<uint8_t> before = RenderChanged();
    Ring(in_view[0], false);
    Ring(in_view[1], true);
    const std::vector<uint8_t> after = RenderChanged();
    Ring(in_view[1], false);
    lv_group_focus_obj(nullptr);
    if (scroller != nullptr) lv_obj_scroll_to_y(scroller, y, LV_ANIM_OFF);
    const double share = static_cast<double>(Changed(before, after)) / (kW * kH);
    Add("medium", "glass changed by a ring move (share)", share, 0, 0.15,
        v.name + ": " + Name(in_view[0]) + " to " + Name(in_view[1]) + ", " + std::to_string(Changed(before, after)) + " px");
}

// --- The ring as LVGL draws it: its outline, and what its ancestors let it draw in (BYTE-90's ui_probe RingClip, RingCount) ---

// Where an object lets its children draw: its box, or — overflow visible — its box grown by its own ext_draw_size, as LVGL's
// lv_obj_redraw clips them; an overflow-visible container with no ext_draw_size still cuts at its box (ui::LetRingOut sets
// both).
Box ChildClip(lv_obj_t *p)
{
    Box b = Coords(p);
    if (lv_obj_has_flag(p, LV_OBJ_FLAG_OVERFLOW_VISIBLE)) {
        const int ext = lv_obj_get_ext_draw_size(p);
        b = {b.x1 - ext, b.y1 - ext, b.x2 + ext, b.y2 + ext};
    }
    return b;
}

constexpr const char *kRingSides[4] = {"left", "top", "right", "bottom"};

// A ring's outer edge, LVGL's: the object's box grown by its outline's width and pad. The pixels of it each side loses to
// the glass or to an ancestor, and which one cuts it. Not measured: a sibling or an overlay drawn over the ring (the status
// bar or the footer over scrolled content, an overlay over a lower screen), and an ancestor's clip_corner rounding the cut.
struct RingCut {
    Box ring;
    int px[4] = {};       // left, top, right, bottom
    std::string by[4];
    int Worst(int *side) const
    {
        int s = 0;
        for (int k = 1; k < 4; ++k) if (px[k] > px[s]) s = k;
        *side = s;
        return px[s];
    }
};

RingCut CutOf(lv_obj_t *o, int width, int pad)
{
    RingCut c;
    const Box box = Coords(o);
    const int grow = width + pad;
    c.ring = {box.x1 - grow, box.y1 - grow, box.x2 + grow, box.y2 + grow};
    Box seen{0, 0, kW - 1, kH - 1};
    std::string by[4] = {"the glass", "the glass", "the glass", "the glass"};
    for (lv_obj_t *p = lv_obj_get_parent(o); p != nullptr; p = lv_obj_get_parent(p)) {
        const Box clip = ChildClip(p);
        if (clip.x1 > seen.x1) { seen.x1 = clip.x1; by[0] = Name(p); }
        if (clip.y1 > seen.y1) { seen.y1 = clip.y1; by[1] = Name(p); }
        if (clip.x2 < seen.x2) { seen.x2 = clip.x2; by[2] = Name(p); }
        if (clip.y2 < seen.y2) { seen.y2 = clip.y2; by[3] = Name(p); }
    }
    const int cut[4] = {seen.x1 - c.ring.x1, seen.y1 - c.ring.y1, c.ring.x2 - seen.x2, c.ring.y2 - seen.y2};
    for (int k = 0; k < 4; ++k) {
        c.px[k] = std::max(0, cut[k]);
        c.by[k] = c.px[k] > 0 ? by[k] : "";
    }
    return c;
}

// The outline an object draws in its current state, if any: width and pad.
bool Outline(lv_obj_t *o, int *width, int *pad)
{
    *width = lv_obj_get_style_outline_width(o, LV_PART_MAIN);
    *pad = lv_obj_get_style_outline_pad(o, LV_PART_MAIN);
    return *width > 0 && lv_obj_get_style_outline_opa(o, LV_PART_MAIN) > LV_OPA_MIN &&
           lv_obj_get_style_opa(o, LV_PART_MAIN) > LV_OPA_MIN;
}

// The ring a control draws open for editing, from the styles ui::RingEditing sets at FOCUS_KEY | EDITED, read without
// putting the control in that state (a roller opens on it).
bool EditingOutline(lv_obj_t *o, int *width, int *pad)
{
    constexpr lv_style_selector_t kEditing = LV_STATE_FOCUS_KEY | LV_STATE_EDITED;
    lv_style_value_t w, p;
    if (lv_obj_get_local_style_prop(o, LV_STYLE_OUTLINE_WIDTH, &w, kEditing) != LV_STYLE_RES_FOUND || w.num <= 0) return false;
    *width = w.num;
    *pad = lv_obj_get_local_style_prop(o, LV_STYLE_OUTLINE_PAD, &p, kEditing) == LV_STYLE_RES_FOUND ? p.num
                                                                                                    : lv_obj_get_style_outline_pad(o, LV_PART_MAIN);
    return true;
}

// The objects in a focused state whose outline is drawn on the glass now: shown, its ring's box in what its ancestors show.
std::vector<lv_obj_t *> RingsDrawn()
{
    std::vector<lv_obj_t *> out;
    for (lv_obj_t *o : AllObjects()) {
        int width = 0, pad = 0;
        if (!lv_obj_has_state(o, LV_STATE_FOCUSED) && !lv_obj_has_state(o, LV_STATE_FOCUS_KEY)) continue;
        if (Hidden(o) || !Outline(o, &width, &pad)) continue;
        const RingCut c = CutOf(o, width, pad);
        if (c.px[0] + c.px[2] < c.ring.W() && c.px[1] + c.px[3] < c.ring.y2 - c.ring.y1 + 1) out.push_back(o);
    }
    return out;
}

std::string FileName(const std::string &s)
{
    std::string f;
    for (char c : s) {
        const bool keep = std::isalnum(static_cast<unsigned char>(c));
        if (keep) f += c;
        else if (!f.empty() && f.back() != '_') f += '_';
    }
    while (!f.empty() && f.back() == '_') f.pop_back();
    return f;
}

// Every control in the screen's walk shows a ring on the glass when focused — the focus brings it into view first. Each
// ringed frame is kept in build/host/audit/rings/, by screen and stop, so a refactor can be proven pixel-identical (cmp);
// the ring cut off by a container or the glass, and the rings drawn at once, are measured on it.
void CheckRings(const std::string &screen, lv_obj_t *scroller)
{
    s_screen = ScreenOf(screen);
    std::vector<std::string> bare;
    std::vector<std::pair<int, std::string>> cuts;  // px, where
    std::vector<std::string> many;
    int count = 0, worst_rings = 1;
    const std::vector<lv_obj_t *> walk = Focusables();
    for (size_t k = 0; k < walk.size(); ++k) {
        lv_obj_t *o = walk[k];
        lv_group_focus_obj(o);
        lv_obj_update_layout(lv_screen_active());
        const Box seen = OnGlass(o);
        if (seen.Empty()) continue;
        ++count;
        lv_obj_remove_state(o, LV_STATE_FOCUS_KEY);  // focused, as a touch leaves it: no ring
        const std::vector<uint8_t> plain = RenderChanged();
        lv_obj_add_state(o, LV_STATE_FOCUS_KEY);
        const std::vector<uint8_t> ringed = RenderChanged();
        const std::string stop = "stop " + std::to_string(k + 1) + " " + Name(o);
        char index[8];
        std::snprintf(index, sizeof index, "%02zu", k + 1);
        SavePng("build/host/audit/rings/" + FileName(screen) + "__" + index + "_" + FileName(Name(o)) + ".png", ringed);
        int width = 0, pad = 0;
        if (Outline(o, &width, &pad)) {
            const RingCut c = CutOf(o, width, pad);
            for (int s = 0; s < 4; ++s) {
                if (c.px[s] > 0) cuts.push_back({c.px[s], stop + " " + kRingSides[s] + " " + std::to_string(c.px[s]) + " px (by " + c.by[s] + ")"});
            }
        }
        if (EditingOutline(o, &width, &pad)) {
            const RingCut c = CutOf(o, width, pad);
            for (int s = 0; s < 4; ++s) {
                if (c.px[s] > 0) cuts.push_back({c.px[s], stop + " editing " + kRingSides[s] + " " + std::to_string(c.px[s]) + " px (by " + c.by[s] + ")"});
            }
        }
        const std::vector<lv_obj_t *> drawn = RingsDrawn();
        if (drawn.size() != 1) {
            std::vector<std::string> names;
            for (lv_obj_t *d : drawn) names.push_back(Name(d));
            many.push_back(stop + ": " + std::to_string(drawn.size()) + " rings (" + Join(names, 4) + ")");
            if (std::abs(static_cast<int>(drawn.size()) - 1) > std::abs(worst_rings - 1)) worst_rings = static_cast<int>(drawn.size());
        }
        lv_obj_remove_state(o, LV_STATE_FOCUS_KEY);
        if (Changed(plain, ringed) < 4 * seen.W()) bare.push_back(Name(o));  // a ring is at least a 4 px stroke along the top
    }
    lv_group_focus_obj(nullptr);
    if (scroller != nullptr) lv_obj_scroll_to_y(scroller, 0, LV_ANIM_OFF);
    if (count > 0) {
        Add("state", "focusable controls with no visible ring", static_cast<double>(bare.size()), 0, 0,
            screen + ": " + (bare.empty() ? std::to_string(count) + " controls, each ringed" : Join(bare, 4)));
        std::stable_sort(cuts.begin(), cuts.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        std::vector<std::string> hits;
        for (const auto &c : cuts) hits.push_back(c.second);
        Add("state", "focus rings cut off (px)", cuts.empty() ? 0 : cuts.front().first, 0, 0,
            screen + ": " + (hits.empty() ? std::to_string(count) + " rings, each whole" : Join(hits, hits.size())));
        Add("state", "rings drawn at once", worst_rings, 1, 1,
            screen + ": " + (many.empty() ? "one ring at each of " + std::to_string(count) + " stops" : Join(many, many.size())));
    }
}

// --- Views ---------------------------------------------------------------------------------------------------------------------

std::vector<std::string> s_views;
std::map<std::string, Box> s_back;  // the footer's Back on each screen

void Measure(const std::string &name, bool specimen)
{
    s_screen = ScreenOf(name);
    View v;
    v.name = name;
    v.specimen = specimen;
    Capture(v);
    CheckType(v);
    CheckPairs(v);
    CheckProximity(v);
    CheckOneOffs(v);
    CheckLeftEdges(v);
    CheckCut(v);
    CheckDisabled(v);
    CheckRingMove(v);
    std::string file = name;
    for (char &c : file) if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    SavePng("build/host/audit/" + file + ".png", v.frame);
    s_views.push_back(name);
    for (lv_obj_t *o : v.order) {
        const Node &n = v.nodes[o];
        if (n.text && n.words == "Back" && n.glass.y1 >= kH - dt::kSpacingFooter && lv_obj_check_type(lv_obj_get_parent(o), &lv_button_class)) {
            s_back[ScreenOf(name)] = Coords(lv_obj_get_parent(o));  // "wifi paired p1" is "wifi paired"'s
        }
    }
}

// The view's page that scrolls by pixel, if it has one.
lv_obj_t *Scroller()
{
    std::vector<lv_obj_t *> all;
    Collect(lv_screen_active(), all);
    for (lv_obj_t *o : all) {
        // A page that claims the screen's swipe (widgets::ClaimPageSwipe) has room to scroll and never does: its own pages turn.
        if (lv_obj_get_parent(o) == lv_screen_active() && lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) &&
            lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN_VER) && lv_obj_get_scroll_bottom(o) > 0 && !Hidden(o)) {
            return o;  // the screen's own column; a paged list view inside it turns pages, never scrolls by pixel
        }
    }
    return nullptr;
}

void Swipe(int32_t x, int32_t y0, int32_t y1);

// The words the glass shows and where each stands: a page turned changes them.
std::string ShownWords()
{
    std::string s;
    for (lv_obj_t *o : AllObjects()) {
        Face f;
        if (!IsText(o, &f) || Hidden(o) || !lv_obj_is_visible(o) || OnGlass(o).Empty()) continue;
        s += std::to_string(Coords(o).y1) + " " + lv_label_get_text(o) + "\n";
    }
    return s;
}

// Where a page's swipe begins and ends: on the heading, under the clock, as the deck's own tests turn its pages (DESIGN → Layout →
// Paging: a swipe begun anywhere on a paged screen turns it).
constexpr int32_t kSwipeNear = dt::kSpacingTarget + dt::kSpacingMd;
constexpr int32_t kSwipeFar = kSwipeNear + 2 * dt::kTouchSwipeDistance;
constexpr int kMostPages = 8;

// A page turned as a person turns it: a swipe up (dir +1) or down (-1), the ring taken off after. True when it turned: no at-end
// cue, nothing pressed, and the words on the glass moved. A swipe that pressed something says so and turns no more.
bool TurnPage(const std::string &name, int dir)
{
    const std::string before = ShownWords();
    const int cues = s_at_ends;
    const size_t depth = router::Depth();
    Swipe(kW / 2, dir > 0 ? kSwipeFar : kSwipeNear, dir > 0 ? kSwipeNear : kSwipeFar);
    router::ClearRing();
    Settle();
    if (router::Depth() != depth || router::OverlayOpen()) {
        std::printf("screen audit: %s: a page's swipe pressed something — its pages not turned\n", name.c_str());
        return false;
    }
    return s_at_ends == cues && ShownWords() != before;
}

// A screen: each glass-full of it — a page of a paged screen, turned by a swipe, or a glass-full of one that scrolls by pixel — then
// its rings.
void Screen(const std::string &name, bool specimen = false, bool paged = false)
{
    Settle();
    lv_obj_t *scroller = Scroller();
    int pages = 1;
    if (paged && scroller == nullptr) {
        while (pages < kMostPages && TurnPage(name, +1)) ++pages;
        for (int k = 1; k < pages; ++k) TurnPage(name, -1);
    }
    if (pages > 1) {
        // A view a page, the first shown again after.
        for (int page = 0; page < pages; ++page) {
            if (page > 0) TurnPage(name, +1);
            Measure(name + " p" + std::to_string(page + 1), specimen);
        }
        for (int k = 1; k < pages; ++k) TurnPage(name, -1);
    } else if (scroller == nullptr) {
        Measure(name, specimen);
    } else {
        // A glass-full a view, each overlapping the last by the page's own padding; the ring move inside a view may scroll, so
        // each view sets its own place.
        const int step = Coords(scroller).y2 - Coords(scroller).y1 + 1 - 2 * dt::kSpacingMd;
        lv_obj_scroll_to_y(scroller, 0, LV_ANIM_OFF);
        Settle();
        const int room = lv_obj_get_scroll_bottom(scroller);
        const int glassfuls = 1 + (room + step - 1) / step;
        for (int page = 0; page < glassfuls; ++page) {
            lv_obj_scroll_to_y(scroller, std::min(page * step, room), LV_ANIM_OFF);
            Settle();
            Measure(name + " p" + std::to_string(page + 1), specimen);
        }
        lv_obj_scroll_to_y(scroller, 0, LV_ANIM_OFF);
        Settle();
    }
    CheckRings(name, scroller);
}

// Presses a control by its words, as OK on it would.
bool Press(const char *words)
{
    for (lv_obj_t *o : AllObjects()) {
        Face f;
        if (!IsText(o, &f) || std::strcmp(lv_label_get_text(o), words) != 0) continue;
        for (lv_obj_t *p = o; p != nullptr; p = lv_obj_get_parent(p)) {
            if (lv_obj_has_flag(p, LV_OBJ_FLAG_CLICKABLE)) {
                if (lv_obj_has_state(p, LV_STATE_DISABLED)) break;  // a disabled control opens nothing
                lv_obj_scroll_to_view_recursive(p, LV_ANIM_OFF);
                lv_obj_send_event(p, LV_EVENT_CLICKED, nullptr);
                Settle();
                return true;
            }
        }
    }
    return false;
}

// --- Across views -------------------------------------------------------------------------------------------------------------

// The screens Back stands apart on: those away from the place most screens share, or every screen when no place leads.
std::set<std::string> BackOutliers(const std::map<std::string, std::set<std::string>> &at_place)
{
    size_t most = 0, leaders = 0;
    for (const auto &[place, screens] : at_place) most = std::max(most, screens.size());
    for (const auto &[place, screens] : at_place) leaders += screens.size() == most;
    std::set<std::string> out;
    for (const auto &[place, screens] : at_place) {
        if (leaders > 1 || screens.size() != most) out.insert(screens.begin(), screens.end());
    }
    return out;
}

// Across views, each metric names the screens it found: the views with an off-role face, the two views a pair's gap spreads
// between, the screens whose Back stands apart.
void CheckAcross()
{
    s_screen.clear();
    std::vector<std::string> faces;
    std::set<std::string> face_screens;
    for (const auto &[entry, screen] : s_off_role) {
        faces.push_back(entry);
        face_screens.insert(screen);
    }
    Add("consistency", "type faces that are no DESIGN.md role", static_cast<double>(s_off_role.size()), 0, 0,
        faces.empty() ? std::string("every text is a role: hero, display, headline, body, label, caption")
                      : Join(faces, 4), face_screens);
    std::map<std::string, std::pair<int, int>> spread;  // roles -> min, max pair gap
    std::map<std::string, std::pair<std::string, std::string>> at;
    for (const auto &[view, p] : s_pairs_seen) {
        auto it = spread.find(p.roles);
        if (it == spread.end()) {
            spread[p.roles] = {p.gap, p.gap};
            at[p.roles] = {view, view};
            continue;
        }
        if (p.gap < it->second.first) { it->second.first = p.gap; at[p.roles].first = view; }
        if (p.gap > it->second.second) { it->second.second = p.gap; at[p.roles].second = view; }
    }
    for (const auto &[roles, mm] : spread) {
        Add("consistency", "pair gap spread across views, by font box " + roles, mm.second - mm.first, 0, dt::kSpacingXs,
            std::to_string(mm.first) + " px in " + at[roles].first + ", " + std::to_string(mm.second) + " px in " + at[roles].second,
            {ScreenOf(at[roles].first), ScreenOf(at[roles].second)});
    }
    if (!s_back.empty()) {
        std::map<std::string, std::set<std::string>> at_place;  // "x, y" -> the screens Back stands there on
        std::string where;
        for (const auto &[screen, b] : s_back) {
            const std::string place = std::to_string(b.x1) + ", " + std::to_string(b.y1);
            if (at_place[place].empty()) where += (where.empty() ? "" : "; ") + screen + " at " + place;
            at_place[place].insert(screen);
        }
        Add("consistency", "places Back stands across screens", static_cast<double>(at_place.size()), 1, 1, where,
            BackOutliers(at_place));
    }
}

std::string Escape(const std::string &s)
{
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

void WriteJson(const char *path, const char *judge, const std::vector<Metric> &metrics)
{
    char at[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(at, sizeof at, "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now));
    FILE *f = std::fopen(path, "w");
    if (f == nullptr) {
        std::printf("screen audit: cannot write %s\n", path);
        return;
    }
    std::fprintf(f, "{\"judge\": \"%s\", \"at\": \"%s\", \"scope\": \"product\", \"metrics\": [\n", judge, at);
    for (size_t i = 0; i < metrics.size(); ++i) {
        const Metric &m = metrics[i];
        std::string screens;
        for (const std::string &name : m.screens) screens += (screens.empty() ? "\"" : ", \"") + Escape(name) + "\"";
        std::fprintf(f, "  {\"dimension\": \"%s\", \"name\": \"%s\", \"value\": %.4g, \"range\": [%.4g, %.4g], \"ok\": %s, \"where\": \"%s\", \"screens\": [%s]}%s\n",
                     m.dimension.c_str(), Escape(m.name).c_str(), m.value, m.lo, m.hi, m.ok ? "true" : "false",
                     Escape(m.where).c_str(), screens.c_str(), i + 1 < metrics.size() ? "," : "");
    }
    std::fprintf(f, "]}\n");
    std::fclose(f);
}

lv_obj_t *FindWords(lv_obj_t *root, const char *words);

// --- The deck's day, as the audit sets it: records as the bridge would send them, made-up names only ------------------------------

namespace model = agent_deck::model;
namespace flow = agent_deck::flow;

model::Agent Agent(uint16_t id, uint16_t parent, const char *name, model::AgentState state, uint32_t since, const char *detail, int8_t ctx,
                   uint32_t tokens, const char *kind = "")
{
    model::Agent a{};
    a.id = id;
    a.parent = parent;
    std::snprintf(a.name, sizeof a.name, "%s", name);
    std::snprintf(a.kind, sizeof a.kind, "%s", kind);
    a.state = state;
    a.since_s = since;
    std::snprintf(a.detail, sizeof a.detail, "%s", detail);
    a.context_pct = ctx;
    a.tokens = tokens;
    return a;
}

void Ask(uint32_t id, uint16_t agent, const char *tool, const char *body)
{
    model::Request r{};
    r.id = id;
    r.agent = agent;
    std::snprintf(r.tool, sizeof r.tool, "%s", tool);
    r.body = body;
    model::OpenRequest(r);
}

// A question of four answers, each a name and its description: long enough that the cards turn by page.
void AskQuestion(uint32_t id, uint16_t agent)
{
    model::Question q{};
    q.id = id;
    q.agent = agent;
    std::snprintf(q.tool, sizeof q.tool, "Deploy");
    q.question = "The deploy failed on the health check after the build passed, and production still serves the last release. How should it go on from here?";
    q.options[0] = "Roll back: Restore the last good release on shop.example.com and stop, so you can read the logs first";
    q.options[1] = "Retry the deploy: Run it again with the same build: the health check may have timed out on a cold start";
    q.options[2] = "Deploy to staging: Send this build to staging.shop.example.com and run the smoke tests there instead";
    q.options[3] = "Stop here: Leave production as it is and write up what failed in the pull request";
    q.option_count = 4;
    model::OpenQuestion(q);
}

constexpr const char *kDeploy = "cd web-shop && npm run build && npm run deploy -- --prod --region eu-west --confirm && curl -fsS https://shop.example.com/health";

void Decided(uint32_t, bool) {}
void Answered(uint32_t, uint8_t, uint8_t) {}
void WifiAsked(model::WifiAsk, int) {}

// The Wi-Fi record at `stage`: the network, its facts and the Mac's networks, as the bridge reports them.
model::Wifi WifiRecord(model::WifiStage stage, const char *name = "Studio")
{
    model::Wifi w;
    w.stage = stage;
    std::snprintf(w.network.name, sizeof w.network.name, "%s", name);
    w.network.locked = true;
    w.network.signal = 3;
    const char *facts[][2] = {{"IP", "192.168.1.42"}, {"Host", "agentdeck-3f2a.local"}, {"Bridge", "Wi-Fi"},
                              {"Router", "192.168.1.1"}, {"Subnet", "255.255.255.0"}, {"MAC", "02:3F:2A:00:00:42"}};
    for (const auto &f : facts) {
        std::snprintf(w.facts[w.fact_count].name, sizeof w.facts[0].name, "%s", f[0]);
        std::snprintf(w.facts[w.fact_count].value, sizeof w.facts[0].value, "%s", f[1]);
        ++w.fact_count;
    }
    const struct { const char *name; bool locked; int signal; } nets[] = {
        {"Lab-2G-Upstairs-Annex", true, 3}, {"Studio", true, 3}, {"Studio-Guest", false, 2}, {"Studio-Upstairs-Guest-5G", true, 1}};
    for (const auto &n : nets) {
        model::Network &to = w.networks[w.network_count++];
        std::snprintf(to.name, sizeof to.name, "%s", n.name);
        to.locked = n.locked;
        to.signal = static_cast<uint8_t>(n.signal);
    }
    return w;
}

// The deck at the approved frames' state: the bridge linked, one session working, its sub-agent, and web-shop needing you with a
// request queued; the settings as they start, the battery read and the deck joined to Studio.
void DeckState()
{
    deck::mock::Stop();
    flow::ClearReturn();
    model::Reset();
    model::SetListeners(Decided, Answered);
    model::SetWifiListener(WifiAsked);
    model::SetLink(true);
    model::SetCablePlugged(true);
    model::Usage u;
    u.five_hour_pct = 42;
    u.five_hour_resets_min = 72;
    u.seven_day_pct = 17;
    u.seven_day_resets_min = 5880;
    model::SetUsage(u);
    model::SetAgent(Agent(1, 0, "agent-deck-studio", model::AgentState::kWorking, 252, "Bash: npm test", 63, 126000));
    model::SetAgent(Agent(2, 1, "Explore", model::AgentState::kWorking, 31, "Grep: kSafeSquare", -1, 18400));
    model::SetAgent(Agent(3, 0, "web-shop", model::AgentState::kNeedsYou, 12, "Bash: npm run deploy", 33, 66000));
    Ask(1001, 3, "Bash", kDeploy);
    model::SetSoundOn(true);
    model::SetInvertOn(false);
    model::SetAutoSleepMinutes(model::kAutoSleepStart);
    model::SetTimeZone(0);
    model::SetWifiOn(true);
    model::SetBattery({84, false});
    model::SetWifi(WifiRecord(model::WifiStage::kJoined));
}

// Four sessions need you, the queue full: web-shop's request, docs-site's question, and a sub-agent's request under each — so the
// overview's count opens the needs-you list, and its rows a request and a question.
void WaitingState()
{
    DeckState();
    model::SetAgent(Agent(4, 3, "Plan", model::AgentState::kNeedsYou, 2, "Edit: a", -1, 5000, "Plan"));
    model::SetAgent(Agent(5, 0, "docs-site", model::AgentState::kNeedsYou, 2, "WebFetch", 14, 27000));
    model::SetAgent(Agent(6, 5, "Explore", model::AgentState::kNeedsYou, 2, "Bash", -1, 3000));
    AskQuestion(2001, 5);
    Ask(1003, 4, "Edit", "x");
    Ask(1004, 6, "Bash", "ls");
}

void QuestionState()
{
    DeckState();
    AskQuestion(2001, 1);
}

void Wifi(model::WifiStage stage)
{
    DeckState();
    model::SetWifi(WifiRecord(stage));
}

// --- The screens, by route -------------------------------------------------------------------------------------------------

// Every deck screen the audit opens by its route (agent_deck/deck_flow.h), with the records it shows, and the name its views and
// metrics carry — the names screen_audit.py maps to the sources that build each screen. `param` names a record the state queued.
// `paged` turns its pages by swipes; never the closed page, which leaves by itself in under 2.3 s.
struct Route { const char *id, *param, *name; void (*state)(); bool paged; };
const Route kScreens[] = {
    {flow::kRouteWaiting, nullptr, "needs you", WaitingState, true},
    {flow::kRouteRequest, "1001", "request", DeckState, true},
    {flow::kRouteQuestion, "2001", "question", QuestionState, true},
    {flow::kRouteClosed, "answered", "closed answered", DeckState, false},
    {flow::kRouteClosed, "timed-out", "closed timed out", DeckState, false},
    {flow::kRouteSettings, nullptr, "settings", DeckState, true},
    {flow::kRouteWifi, nullptr, "wifi joined", DeckState, true},  // the first of the Wi-Fi page's: the stage the walk reaches
    {flow::kRouteWifi, nullptr, "wifi not connected", [] { Wifi(model::WifiStage::kNotJoined); }, true},
    {flow::kRouteWifi, nullptr, "wifi no bridge", [] { Wifi(model::WifiStage::kNotJoined); model::SetLink(false); }, true},
    {flow::kRouteWifi, nullptr, "wifi off", [] { Wifi(model::WifiStage::kNotJoined); model::SetWifiOn(false); }, true},
    {flow::kRouteWifi, nullptr, "wifi saved", [] { Wifi(model::WifiStage::kSaved); }, true},
    {flow::kRouteWifi, nullptr, "wifi asking", [] { Wifi(model::WifiStage::kAsking); }, true},
    {flow::kRouteWifi, nullptr, "wifi networks", [] { Wifi(model::WifiStage::kChoosing); }, true},
    {flow::kRouteWifi, nullptr, "wifi joining", [] { Wifi(model::WifiStage::kJoining); }, true},
    {flow::kRouteWifi, nullptr, "wifi pairing", [] { Wifi(model::WifiStage::kPairing); }, true},
    {flow::kRouteWifi, nullptr, "wifi failed",
     [] {
         model::Wifi w = WifiRecord(model::WifiStage::kFailed);
         w.failure = model::WifiFailure::kWrongPassword;
         w.failed_step = 1;
         DeckState();
         model::SetWifi(w);
     },
     true},
    {flow::kRouteWifi, nullptr, "wifi paired", [] { Wifi(model::WifiStage::kPaired); }, true},
};

std::string NameOfRoute(const std::string &id)
{
    for (const Route &r : kScreens) {
        if (id == r.id) return r.name;
    }
    return id;  // a route the audit does not open: screen_audit.py counts it touched by any UI change
}

// Pages turned as the keys turn them: OK opens the page dots, `key` turns a page `times`, OK closes them (STICKY_AGENT_DECK §4.2).
void TurnByDots(uint32_t key, int times)
{
    lv_obj_t *dots = deck::home::Look().dots_stop;
    if (dots == nullptr) return;
    router::Focus(dots);
    lv_obj_send_event(dots, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < times; ++i) lv_obj_send_event(dots, LV_EVENT_KEY, &key);
    lv_obj_send_event(dots, LV_EVENT_CLICKED, nullptr);
}

// Home with nothing over it, the deck in `state`, the carousel on its overview and no ring on the glass.
void HomeAt(void (*state)())
{
    router::PopToRoot();
    Settle();
    state();
    Settle();
    const deck::home::Probe p = deck::home::Look();
    if (p.carousel && p.page != 0) TurnByDots(LV_KEY_UP, p.page);
    router::ClearRing();
    Settle();
}

// --- The ux-designer's proxy: the presses from Home to each screen, through the routes the controls push ---------------------

using Callbacks = std::set<lv_event_cb_t>;

// Every event callback attached to an object of the screen on view.
Callbacks CallbacksOn(lv_obj_t *root)
{
    std::vector<lv_obj_t *> all;
    Collect(root, all);
    Callbacks out;
    for (lv_obj_t *o : all) {
        for (uint32_t i = 0; i < lv_obj_get_event_count(o); ++i) out.insert(lv_event_dsc_get_cb(lv_obj_get_event_dsc(o, i)));
    }
    return out;
}

// Each route's screen known by the callbacks only it attaches — the deck's own (its screens' Back, Deny, Send, rows), never the
// kit's that every screen shares — learnt by opening each route once over home in the walk's state.
std::vector<std::pair<std::string, Callbacks>> s_own;

void LearnRoutes()
{
    std::vector<std::pair<std::string, Callbacks>> all;
    for (const Route &r : kScreens) {
        bool known = false;
        for (const auto &a : all) known = known || a.first == r.id;
        if (known) continue;
        HomeAt(WaitingState);
        if (router::PushRoute(r.id, r.param) != ESP_OK) {
            std::printf("screen audit: %s did not open for the route walk\n", r.id);
            continue;
        }
        Settle();
        all.push_back({r.id, CallbacksOn(lv_screen_active())});
    }
    s_own.clear();
    for (const auto &[id, cbs] : all) {
        Callbacks own = cbs;
        for (const auto &[other, theirs] : all) {
            if (other == id) continue;
            for (lv_event_cb_t cb : theirs) own.erase(cb);
        }
        s_own.push_back({id, own});
    }
}

// The route of the screen on view: the one whose own callbacks it holds most of.
std::string RouteOnView()
{
    const Callbacks now = CallbacksOn(lv_screen_active());
    std::string best;
    size_t most = 0;
    for (const auto &[id, own] : s_own) {
        size_t n = 0;
        for (lv_event_cb_t cb : own) n += now.count(cb);
        if (n > most) { most = n; best = id; }
    }
    return best.empty() ? "unknown" : best;
}

// From home in the walk's state, the controls at `presses` pressed one after another, as OK presses each: the screen they reach.
void ReachScreen(const std::vector<size_t> &presses)
{
    HomeAt(WaitingState);
    for (size_t k : presses) {
        const std::vector<lv_obj_t *> walk = Focusables();
        if (k >= walk.size()) return;
        lv_obj_send_event(walk[k], LV_EVENT_CLICKED, nullptr);
        Settle();
    }
}

// The route the screen's `k`th control opens when OK presses it: pressed, on the screen `presses` reaches with the deck's state set
// afresh, so an answer or a toggle pressed before is undone. Empty when it opened none — it answered, went back, opened an overlay
// or did nothing.
std::string RouteOf(const std::vector<size_t> &presses, size_t k)
{
    ReachScreen(presses);
    const std::vector<lv_obj_t *> walk = Focusables();
    if (k >= walk.size()) return "";
    const size_t depth = router::Depth();
    lv_obj_send_event(walk[k], LV_EVENT_CLICKED, nullptr);
    Settle();
    return router::Depth() > depth ? RouteOnView() : "";
}

struct Reach { std::vector<std::string> path; std::vector<size_t> presses_at; int presses; std::string trail; };

// The screens a walk passes: Home and each it opens on the way.
std::set<std::string> PathScreens(const Reach &r)
{
    std::set<std::string> out = {"home"};
    for (const std::string &id : r.path) out.insert(NameOfRoute(id));
    return out;
}

// The ux-designer's metrics: the screens opened to reach each, and the most presses to reach any.
void WriteFlow(const std::map<std::string, Reach> &seen)
{
    const size_t before = s_metrics.size();
    s_screen.clear();
    int most = 0;
    const Reach *farthest = nullptr;
    for (const auto &[route, r] : seen) {
        if (route.empty()) continue;
        Add("flow", "screens opened from Home to " + route, static_cast<double>(r.path.size()), 0, 3,
            r.trail + ": " + std::to_string(r.presses) + " presses", PathScreens(r));
        if (r.presses > most) { most = r.presses; farthest = &r; }
    }
    // [J] ten presses: ten partial refreshes, about ten seconds on the glass
    Add("flow", "most presses from Home to a screen", most, 0, 10,
        (farthest ? farthest->trail : std::string()) + ": " + std::to_string(most) + " presses",
        farthest ? PathScreens(*farthest) : std::set<std::string>{"home"});
    const std::vector<Metric> flow(s_metrics.begin() + static_cast<long>(before), s_metrics.end());
    s_metrics.resize(before);
    router::PopToRoot();
    Settle();
    WriteJson(".cache/harness/proxies/ux-designer.json", "ux-designer", flow);
    std::printf("route walk: %zu screens reached from Home, the farthest %d presses — .cache/harness/proxies/ux-designer.json\n",
                seen.size() - 1, most);
}

// From home's overview with four sessions waiting, breadth first: a fresh screen's first press only rings its first control (DESIGN →
// Focus and input), DOWN or UP walks the walk one control a press, OK opens. Depth is the screens opened on the way; past 3 a person
// loses the way back (ux-designer: the task flow, fewest steps).
void WalkRoutes()
{
    LearnRoutes();
    std::map<std::string, Reach> seen;
    std::vector<std::string> queue = {""};
    seen[""] = {{}, {}, 0, "Home"};
    for (size_t q = 0; q < queue.size(); ++q) {
        const Reach here = seen[queue[q]];
        ReachScreen(here.presses_at);
        std::vector<std::string> names;
        for (lv_obj_t *o : Focusables()) names.push_back(Name(o));
        for (size_t k = 0; k < names.size(); ++k) {
            const std::string route = RouteOf(here.presses_at, k);
            if (route.empty() || seen.count(route)) continue;
            Reach next = here;
            next.path.push_back(route);
            next.presses_at.push_back(k);
            // The ring, then DOWN k times or UP round the end (the walk wraps, router.cpp), then OK.
            next.presses = here.presses + 1 + static_cast<int>(std::min(k, names.size() - k)) + 1;
            next.trail = here.trail + " > " + names[k];
            seen[route] = next;
            queue.push_back(route);
        }
    }
    WriteFlow(seen);
}

// Home's states: the carousel's overview and each agent's page — a session, a sub-agent, one that needs you with its Review — turned
// to by the page dots as the keys turn them, then standby, home's own state when another deck is the active one
// (STICKY_AGENT_DECK §4.2, §4.9).
void AuditHome()
{
    HomeAt(DeckState);
    Screen("home");
    const int pages = deck::home::Look().pages;
    for (int page = 1; page < pages; ++page) {
        HomeAt(DeckState);
        TurnByDots(LV_KEY_DOWN, page);
        router::ClearRing();
        Settle();
        const deck::home::Probe p = deck::home::Look();
        const char *name = p.review != nullptr                                ? "needs-you page"
                           : FindWords(lv_screen_active(), "Explore") != nullptr ? "sub-agent page"
                                                                                 : "session page";
        Screen(name);
    }
    HomeAt(DeckState);
    model::SetStandby(true);
    Settle();
    router::ClearRing();
    Screen("standby");
    model::Reset();  // off standby
    Settle();
}

// Every deck screen, opened by its route over home with the records it shows.
void AuditScreens()
{
    for (const Route &r : kScreens) {
        HomeAt(r.state);
        if (router::PushRoute(r.id, r.param) != ESP_OK) {
            std::printf("screen audit: %s (%s) did not open\n", r.id, r.name);
            continue;
        }
        Screen(r.name, false, r.paged);
    }
}

// The stacked status block in place of the request on view, as a request answered in the terminal leaves it (STICKY_AGENT_DECK §4.6):
// the deck has no status line, so this is where its news stands.
void AuditStatusBlock()
{
    HomeAt(DeckState);
    if (router::PushRoute(flow::kRouteRequest, "1001") != ESP_OK) {
        std::printf("screen audit: the request did not open for its status block\n");
        return;
    }
    Settle();
    model::CloseRequest(1001, model::CloseReason::kAnsweredElsewhere);
    Settle();
    if (FindWords(lv_screen_active(), "Answered") == nullptr) {
        std::printf("screen audit: the request closed elsewhere showed no status block\n");
        return;
    }
    Screen("request closed");
}

// The deck's overlays: the time zone's select sheet over the settings and the joined network's Forget dialog over the Wi-Fi page,
// each opened as OK opens it. The deck has no keyboard: the Mac types the network's password (STICKY_AGENT_DECK §12.1).
void AuditOverlays()
{
    struct Overlay { const char *route, *control, *name; };
    static const Overlay kOverlays[] = {{flow::kRouteSettings, "Time zone", "time zone sheet"}, {flow::kRouteWifi, "Studio", "forget dialog"}};
    for (const Overlay &o : kOverlays) {
        HomeAt(DeckState);
        router::PushRoute(o.route);
        Settle();
        if (!Press(o.control) || !router::OverlayOpen()) {
            std::printf("screen audit: the %s did not open\n", o.name);
            continue;
        }
        Measure(o.name, false);
        CheckRings(o.name, nullptr);
        router::DismissOverlays();
        Settle();
    }
}

// --- The fixture: the measures themselves, on two labels set at known gaps ---------------------------------------------------

// The rows the glass inks in a box, drawn with only `keep` showing of `labels`.
Box InkAlone(lv_obj_t *keep, const std::vector<lv_obj_t *> &labels)
{
    for (lv_obj_t *l : labels) {
        if (l != keep) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
    }
    const std::vector<uint8_t> glass = Render();
    for (lv_obj_t *l : labels) lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
    return InkBox(glass, nullptr, Coords(keep));
}

constexpr int kFixtureGaps[2] = {dt::kSpacingSm, dt::kSpacingLg};

// On a screen of paper, a column of two cards, each a label's line over a caption's, `kFixtureGaps[k]` px apart by font box:
// the labels, title then caption, card by card; none when the faces are missing.
std::vector<lv_obj_t *> BuildFixture(lv_obj_t *scr)
{
    const lv_font_t *title = ui::Bitcount(dt::kTypographyLabel.size_px, dt::kTypographyLabel.weight);
    const lv_font_t *body = ui::Bitcount(dt::kTypographyCaption.size_px, dt::kTypographyCaption.weight);
    std::vector<lv_obj_t *> labels;
    if (title == nullptr || body == nullptr) return labels;
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);  // LVGL's own default theme is none here: paper, as a screen sets
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t *column = lv_obj_create(scr);
    lv_obj_set_size(column, kW, kH);
    lv_obj_remove_flag(column, LV_OBJ_FLAG_SCROLLABLE);
    for (int k = 0; k < 2; ++k) {
        lv_obj_t *card = lv_obj_create(column);
        lv_obj_set_pos(card, 40, 100 + 300 * k);
        lv_obj_set_size(card, 400, 200);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *a = lv_label_create(card), *b = lv_label_create(card);
        lv_obj_set_style_text_font(a, title, 0);
        lv_obj_set_style_text_font(b, body, 0);
        lv_label_set_text(a, "Hello there");
        lv_label_set_text(b, "A line below it");
        lv_obj_set_pos(a, 0, 0);
        lv_obj_set_pos(b, 0, lv_font_get_line_height(title) + kFixtureGaps[k]);
        labels.push_back(a);
        labels.push_back(b);
    }
    return labels;
}

// The fixture's labels measured as every view is: the audit's font boxes must stand exactly the set gap apart, its ink gaps
// must match each label drawn alone, and its pair metric must carry the worst font-box gap.
int CheckFixture()
{
    lv_obj_t *before = lv_screen_active();
    lv_obj_t *scr = lv_obj_create(nullptr);
    lv_screen_load(scr);
    const std::vector<lv_obj_t *> labels = BuildFixture(scr);
    if (labels.empty()) {
        std::printf("screen audit fixture: FAIL no Bitcount face for label or caption\n");
        return 1;
    }
    const int *gaps = kFixtureGaps;
    Settle();
    int bad = 0;
    auto check = [&](bool ok, const std::string &what) {
        if (!ok) { ++bad; std::printf("screen audit fixture: FAIL %s\n", what.c_str()); }
    };
    View v;
    v.name = "fixture";
    const size_t metrics = s_metrics.size(), pairs = s_pairs_seen.size();
    Capture(v);
    for (int k = 0; k < 2; ++k) {
        const Node &a = v.nodes[labels[2 * k]], &b = v.nodes[labels[2 * k + 1]];
        const Box ink_a = InkAlone(labels[2 * k], labels), ink_b = InkAlone(labels[2 * k + 1], labels);
        const std::string at = "the pair " + std::to_string(gaps[k]) + " px apart";
        check(a.text && b.text, at + ": both labels read as text");
        check(GapBetween(a.font, b.font) == gaps[k], at + ": font-box gap " + std::to_string(GapBetween(a.font, b.font)));
        check(GapBetween(a.ink, b.ink) == GapBetween(ink_a, ink_b),
              at + ": ink gap " + std::to_string(GapBetween(a.ink, b.ink)) + ", drawn alone " + std::to_string(GapBetween(ink_a, ink_b)));
        check(a.ink.y1 >= a.font.y1 && a.ink.y2 <= a.font.y2 && b.ink.y1 >= b.font.y1, at + ": the ink inside its font box");
    }
    CheckPairs(v);
    std::set<double> seen;
    for (size_t i = metrics; i < s_metrics.size(); ++i) {
        if (s_metrics[i].name.rfind("pair gap by font box", 0) == 0) seen.insert(s_metrics[i].value);
    }
    check(seen.count(dt::kSpacingLg) == 1, "the pair metric carries the worst font-box gap, " + std::to_string(dt::kSpacingLg) + " px");
    s_metrics.resize(metrics);
    s_pairs_seen.resize(pairs);
    lv_screen_load(before);
    lv_obj_delete(scr);
    std::printf("screen audit fixture: %s\n", bad ? "FAIL" : "font boxes and ink at their known gaps");
    return bad;
}

// --- The ring fixture: rings cut a known amount on each side, let out, and drawn two at once ------------------------------------

// A button with the one ring (ui::RingOutside), 160 x 64 at x, y in `parent`, out of the group: the fixture sets its states.
lv_obj_t *RingFixtureButton(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_group_remove_obj(b);
    lv_obj_remove_state(b, static_cast<lv_state_t>(LV_STATE_FOCUSED | LV_STATE_FOCUS_KEY));
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, 160, dt::kSpacingTarget);
    ui::RingOutside(b);
    return b;
}

// A box 400 x 200 at 40, 300 on the screen, no padding and no scroll: it cuts its children at its edge unless it lets them out.
lv_obj_t *RingFixtureBox(lv_obj_t *scr)
{
    lv_obj_t *box = lv_obj_create(scr);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 40, 300);
    lv_obj_set_size(box, 400, 200);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    return box;
}

lv_obj_t *RingFixtureScreen()
{
    lv_obj_t *scr = lv_obj_create(nullptr);
    lv_screen_load(scr);
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    return scr;
}

// The ring's measures on known layouts, each on a screen of its own: a button in a clipping box, placed so the box cuts its
// ring a known amount on one side; the same in a box that lets it out (ui::LetRingOut), whole; in a box set overflow visible
// with no ext_draw_size, still cut; a button open for editing (ui::RingEditing, its 6 px stroke), read by EditingOutline. Each
// is read by the measure and drawn so on the glass: the ring's changed pixels end where the measure says. Then two buttons
// ringed at once read two rings, and one alone one.
// One check of the ring fixture: counted in `bad`, said when it fails.
void RingCheck(int &bad, bool ok, const std::string &what)
{
    if (!ok) { ++bad; std::printf("screen audit ring fixture: FAIL %s\n", what.c_str()); }
}

constexpr int kRingReach = dt::kSpacingFocusOffset + dt::kSpacingStrokeFocus;   // 8
constexpr int kRingEditReach = dt::kSpacingFocusOffset + dt::kSpacingStrokeEdit;  // 10
enum class RingBox { kClips, kLetOut, kOverflowOnly };
// A ring fixture case: where a button stands in a 400 x 200 box that clips, lets its ring out or is only overflow
// visible, open for editing or not, and how much of its ring the box cuts on each side (left, top, right, bottom).
struct RingCase { const char *what; RingBox box; bool editing; int x, y; int cut[4]; };

// The outline the button wears, and on an open one its editing outline: the reach a ring is drawn at.
void CheckRingOutline(int &bad, lv_obj_t *button, const RingCase &t, const std::string &at, int *width, int *pad, int *edit_width,
                      int *edit_pad)
{
    const bool drawn = Outline(button, width, pad);
    RingCheck(bad, drawn && *width + *pad == (t.editing ? kRingEditReach : kRingReach),
              at + "an outline " + std::to_string(*width) + " + " + std::to_string(*pad));
    if (t.editing) {
        RingCheck(bad, EditingOutline(button, edit_width, edit_pad) && *edit_width == *width && *edit_pad == *pad,
                  at + "the editing outline read " + std::to_string(*edit_width) + " + " + std::to_string(*edit_pad));
    }
}

// The cut the measure reads on each side, against the case's.
void CheckRingCut(int &bad, const RingCut &c, const RingCase &t, const std::string &at)
{
    std::string read, want;
    bool same = true;
    for (int k = 0; k < 4; ++k) {
        same = same && c.px[k] == t.cut[k];
        read += (k ? ", " : "") + std::to_string(c.px[k]);
        want += (k ? ", " : "") + std::to_string(t.cut[k]);
    }
    RingCheck(bad, same, at + "cut " + read + " px (left, top, right, bottom), not " + want);
}

// One case: the button drawn plain and ringed, its outline, its cut, the ring's ink on the glass where the measure puts it.
void RingFixtureCase(int &bad, lv_obj_t *before, const RingCase &t)
{
    lv_obj_t *scr = RingFixtureScreen();
    lv_obj_t *box = RingFixtureBox(scr);
    if (t.box == RingBox::kLetOut) ui::LetRingOut(box);
    if (t.box == RingBox::kOverflowOnly) lv_obj_set_overflow_visible(box, true);
    lv_obj_t *button = RingFixtureButton(box, t.x, t.y);
    if (t.editing) ui::RingEditing(button);
    Settle();
    const std::vector<uint8_t> plain = Render();
    lv_obj_add_state(button, t.editing ? static_cast<lv_state_t>(LV_STATE_FOCUS_KEY | LV_STATE_EDITED) : LV_STATE_FOCUS_KEY);
    lv_obj_update_layout(scr);
    const std::vector<uint8_t> ringed = Render();
    const std::string at = std::string(t.what) + ": ";
    int width = 0, pad = 0, edit_width = 0, edit_pad = 0;
    CheckRingOutline(bad, button, t, at, &width, &pad, &edit_width, &edit_pad);
    const RingCut c = t.editing ? CutOf(button, edit_width, edit_pad) : CutOf(button, width, pad);
    CheckRingCut(bad, c, t, at);
    const Box ink = InkBox(ringed, &plain, {0, 0, kW - 1, kH - 1});
    const Box drawn_at{c.ring.x1 + t.cut[0], c.ring.y1 + t.cut[1], c.ring.x2 - t.cut[2], c.ring.y2 - t.cut[3]};
    RingCheck(bad, ink.x1 == drawn_at.x1 && ink.y1 == drawn_at.y1 && ink.x2 == drawn_at.x2 && ink.y2 == drawn_at.y2,
              at + "the glass draws the ring at " + std::to_string(ink.x1) + ", " + std::to_string(ink.y1) + " to " + std::to_string(ink.x2) +
                  ", " + std::to_string(ink.y2) + "; the measure " + std::to_string(drawn_at.x1) + ", " + std::to_string(drawn_at.y1) + " to " +
                  std::to_string(drawn_at.x2) + ", " + std::to_string(drawn_at.y2));
    RingCheck(bad, RingsDrawn().size() == 1, at + std::to_string(RingsDrawn().size()) + " rings drawn at once");
    lv_screen_load(before);
    lv_obj_delete(scr);
}

// Two rings at once: both buttons' states set here, then one taken off.
void RingFixtureTwo(int &bad, lv_obj_t *before)
{
    lv_obj_t *scr = RingFixtureScreen();
    lv_obj_t *a = RingFixtureButton(scr, 40, 100), *b = RingFixtureButton(scr, 40, 300);
    lv_obj_add_state(a, LV_STATE_FOCUS_KEY);
    lv_obj_add_state(b, LV_STATE_FOCUS_KEY);
    lv_obj_update_layout(scr);
    RingCheck(bad, RingsDrawn().size() == 2, "two ringed: " + std::to_string(RingsDrawn().size()) + " rings drawn at once");
    lv_obj_remove_state(b, LV_STATE_FOCUS_KEY);
    lv_obj_update_layout(scr);
    RingCheck(bad, RingsDrawn().size() == 1, "one ringed: " + std::to_string(RingsDrawn().size()) + " rings drawn at once");
    lv_screen_load(before);
    lv_obj_delete(scr);
}

int CheckRingFixture()
{
    lv_obj_t *before = lv_screen_active();
    int bad = 0;
    constexpr int kRight = 400 - 160, kBottom = 200 - dt::kSpacingTarget, kMid = (200 - dt::kSpacingTarget) / 2;
    const RingCase cases[] = {
        {"cut at the bottom", RingBox::kClips, false, 120, kBottom, {0, 0, 0, kRingReach}},
        {"cut on the left", RingBox::kClips, false, 3, kMid, {kRingReach - 3, 0, 0, 0}},
        {"cut at the top", RingBox::kClips, false, 120, 0, {0, kRingReach, 0, 0}},
        {"cut on the right", RingBox::kClips, false, kRight, kMid, {0, 0, kRingReach, 0}},
        {"let out", RingBox::kLetOut, false, 120, kBottom, {0, 0, 0, 0}},
        {"overflow visible with no ext_draw_size", RingBox::kOverflowOnly, false, 120, kBottom, {0, 0, 0, kRingReach}},
        {"open for editing, cut on the right", RingBox::kClips, true, kRight - 3, kMid, {0, 0, kRingEditReach - 3, 0}},
    };
    for (const RingCase &t : cases) {
        RingFixtureCase(bad, before, t);
    }
    RingFixtureTwo(bad, before);
    std::printf("screen audit ring fixture: %s\n", bad ? "FAIL" : "rings cut a known amount on each side, open for editing and in a box overflow visible without reach; one let out whole; two rings at once");
    return bad;
}

// --- The disabled fixture: a reason far from its control, found only when the control names it ----------------------

// A disabled action button low on a screen of paper and a caption far above it, linked as its reason or not: the reason
// metric reads 0 linked and 1 unlinked.
// The off-scale padding's exemptions on known layouts, each on a screen of its own: a row padded 92 px left for a picture standing
// 16 px in with 16 px after it is that picture's room; the same with words there instead, or the picture 10 px in, or nothing,
// is an off-scale padding still; and a box padded 200 px at its foot outside any band that scrolls is one too.
int CheckRoomFixture()
{
    lv_obj_t *before = lv_screen_active();
    int bad = 0;
    enum class Holder { kPicture, kWords, kPictureOffScale, kNothing, kTallFoot };
    const struct { Holder holder; bool excused; const char *what; } kCases[] = {
        {Holder::kPicture, true, "a picture 16 px in with 16 px after it"},
        {Holder::kWords, false, "words in the room"},
        {Holder::kPictureOffScale, false, "a picture 10 px in"},
        {Holder::kNothing, false, "nothing in the room"},
        {Holder::kTallFoot, false, "a 200 px foot outside a band that scrolls"},
    };
    for (const auto &c : kCases) {
        lv_obj_t *scr = RingFixtureScreen();
        lv_obj_t *row = lv_obj_create(scr);
        lv_obj_remove_style_all(row);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_SCROLLABLE);  // a plain box: a band that scrolls keeps its own room
        lv_obj_set_pos(row, dt::kSpacingEdge, 100);
        lv_obj_set_size(row, dt::kSpacingContent, c.holder == Holder::kTallFoot ? 300 : dt::kSpacingListRowHeight);
        if (c.holder == Holder::kTallFoot) {
            lv_obj_set_style_pad_bottom(row, 200, 0);
        } else {
            lv_obj_set_style_pad_left(row, 92, 0);
        }
        lv_obj_t *words = lv_label_create(row);
        lv_label_set_text(words, "web-shop");
        if (c.holder == Holder::kWords) {
            lv_obj_t *stray = lv_label_create(scr);
            lv_label_set_text(stray, "ab");
            lv_obj_set_pos(stray, dt::kSpacingEdge + dt::kSpacingMd, 110);
            lv_obj_set_width(stray, 60);
        } else if (c.holder == Holder::kPicture || c.holder == Holder::kPictureOffScale) {
            lv_obj_t *picture = lv_obj_create(scr);
            lv_obj_remove_style_all(picture);
            lv_obj_remove_flag(picture, LV_OBJ_FLAG_CLICKABLE);  // a picture: no words, no press
            lv_obj_set_size(picture, 60, 48);
            lv_obj_set_pos(picture, dt::kSpacingEdge + (c.holder == Holder::kPicture ? dt::kSpacingMd : 10), 110);
        }
        Settle();
        View v;
        v.name = "fixture";
        const size_t metrics = s_metrics.size();
        Capture(v);
        CheckOneOffs(v);
        const double off = s_metrics.size() > metrics ? s_metrics.back().value : -1;
        s_metrics.resize(metrics);
        if ((off == 0) != c.excused) {
            ++bad;
            std::printf("screen audit room fixture: FAIL %s: %g off-scale value(s), expected %s\n", c.what, off,
                        c.excused ? "none" : "one");
        }
        lv_screen_load(before);
        lv_obj_delete(scr);
    }
    return bad;
}

int CheckDisabledFixture()
{
    lv_obj_t *before = lv_screen_active();
    int bad = 0;
    for (const bool linked : {true, false}) {
        lv_obj_t *scr = RingFixtureScreen();
        lv_obj_t *words = lv_label_create(scr);
        const auto &caption = dt::kTypographyCaption;
        lv_obj_set_style_text_font(words, ui::Bitcount(caption.size_px, caption.weight), 0);
        lv_label_set_text(words, "3 of 8 characters needed");
        lv_obj_set_pos(words, 40, 100);
        lv_obj_t *button = widgets::MakeButton(scr, "Join", widgets::ButtonVariant::kAction, 200);
        lv_obj_set_pos(button, 40, 600);
        lv_obj_add_state(button, LV_STATE_DISABLED);
        if (linked) widgets::LinkDisabledReason(button, words);
        Settle();
        View v;
        v.name = "fixture";
        const size_t metrics = s_metrics.size();
        Capture(v);
        CheckDisabled(v);
        const double silent = s_metrics.size() > metrics ? s_metrics.back().value : -1;
        s_metrics.resize(metrics);
        if (silent != (linked ? 0 : 1)) {
            ++bad;
            std::printf("screen audit disabled fixture: FAIL %s reason 500 px above: %g silent\n",
                        linked ? "a linked" : "an unlinked", silent);
        }
        lv_screen_load(before);
        lv_obj_delete(scr);
    }
    // The link: a second call replaces the reason, and the reason's deletion clears it, either going first.
    lv_obj_t *scr = RingFixtureScreen();
    lv_obj_t *control = lv_obj_create(scr), *one = lv_label_create(scr), *two = lv_label_create(scr);
    widgets::LinkDisabledReason(control, one);
    widgets::LinkDisabledReason(control, two);
    const bool replaced = widgets::DisabledReason(control) == two;
    lv_obj_delete(two);
    const bool cleared = widgets::DisabledReason(control) == nullptr;
    widgets::LinkDisabledReason(control, one);
    lv_obj_delete(control);
    lv_obj_delete(one);  // its unhooked link is not called on a freed cell
    if (!replaced || !cleared) {
        ++bad;
        std::printf("screen audit disabled fixture: FAIL the link %s\n",
                    replaced ? "outlives its reason" : "was not replaced");
    }
    lv_screen_load(before);
    lv_obj_delete(scr);
    std::printf("screen audit disabled fixture: %s\n",
                bad ? "FAIL" : "a reason far above is told when linked, silent when not");
    return bad;
}

// LVGL on the host: its heap grown as the firmware's PSRAM grows it, a glass-sized display read as the glass reads it, and
// a keypad in a group, as the buttons are.
bool StartLvgl()
{
    lv_init();
    // LVGL's own defaults give it a 64 KB heap, and no pool it adds may be larger; the deck's screens need megabytes, as the
    // firmware's PSRAM gives it: 256 more pools of 60 KB.
    constexpr size_t kPool = 60 * 1024, kPools = 256;
    alignas(16) static uint8_t heap[kPool * kPools];
    for (size_t i = 0; i < kPools; ++i) {
        if (lv_mem_add_pool(heap + i * kPool, kPool) == nullptr) {
            std::printf("screen audit: LVGL took no more memory\n");
            return false;
        }
    }
    lv_tick_set_cb(Ticks);
    lv_display_t *display = lv_display_create(kW, kH);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_L8);
    lv_display_set_buffers(display, s_l8, nullptr, sizeof s_l8, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, Flush);
    lv_display_set_theme(display, nullptr);
    s_keys = lv_indev_create();
    lv_indev_set_type(s_keys, LV_INDEV_TYPE_KEYPAD);
    lv_indev_set_read_cb(s_keys, [](lv_indev_t *, lv_indev_data_t *data) { data->state = LV_INDEV_STATE_RELEASED; });
    lv_indev_t *finger = lv_indev_create();
    lv_indev_set_type(finger, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(finger, [](lv_indev_t *indev, lv_indev_data_t *data) {
        data->point.x = s_finger_x;
        data->point.y = s_finger_y;
        data->state = s_finger_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        if (s_touch_hook != nullptr) s_touch_hook(indev, data);
    });
    s_group = lv_group_create();
    lv_group_set_default(s_group);
    lv_indev_set_group(s_keys, s_group);
    return true;
}

// The finger presses at (x, y0), moves to y1 a few px a read, and lifts.
void Swipe(int32_t x, int32_t y0, int32_t y1)
{
    s_finger_x = x;
    s_finger_y = y0;
    s_finger_down = true;
    Settle();
    const int32_t steps = std::abs(y1 - y0) / 6 + 1;
    for (int32_t i = 1; i <= steps; ++i) {
        s_finger_y = y0 + (y1 - y0) * i / steps;
        s_ms += 40;
        lv_timer_handler();
    }
    s_finger_down = false;
    Settle();
    Settle();
}

lv_obj_t *FindWords(lv_obj_t *root, const char *words)
{
    if (lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), words) == 0) return root;
    for (uint32_t i = 0; i < lv_obj_get_child_count(root); ++i) {
        if (lv_obj_t *found = FindWords(lv_obj_get_child(root, static_cast<int32_t>(i)), words)) return found;
    }
    return nullptr;
}

lv_obj_t *FindLastWords(lv_obj_t *root, const char *words)
{
    for (int32_t i = static_cast<int32_t>(lv_obj_get_child_count(root)) - 1; i >= 0; --i) {
        if (lv_obj_t *found = FindLastWords(lv_obj_get_child(root, i), words)) return found;
    }
    return lv_obj_check_type(root, &lv_label_class) && std::strcmp(lv_label_get_text(root), words) == 0 ? root : nullptr;
}

// One list screen of the deck, on its first page: a swipe up begun on the foot's button (`foot_words`: Back, Dismiss) presses nothing;
// on a paged list it turns to the next page and one down begun at the glass's top turns it back; on the needs-you list, which never
// pages (four rows, four requests at most), nothing turns and the at-end cue says so (DESIGN → Layout → Paging;
// STICKY_AGENT_DECK §4.3). `first_words` are a first-page row's words, found nowhere else on the screen.
bool ListScreenSwipes(const char *what, const char *first_words, const char *foot_words, bool paged)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_t *first = FindWords(screen, first_words);
    lv_obj_t *foot = FindLastWords(screen, foot_words);
    if (first == nullptr || foot == nullptr) {
        std::printf("screen audit: FAIL %s: its first row or %s not found\n", what, foot_words);
        return false;
    }
    const size_t depth = router::Depth();
    const int cues = s_at_ends;
    lv_area_t at;
    lv_obj_get_coords(foot, &at);
    Swipe((at.x1 + at.x2) / 2, (at.y1 + at.y2) / 2, (at.y1 + at.y2) / 2 - 2 * dt::kTouchSwipeDistance);
    if (router::Depth() != depth) {  // the swipe pressed the foot's button: the screen and its rows are gone
        std::printf("screen audit: FAIL %s's swipe up from %s pressed %s\n", what, foot_words, foot_words);
        return false;
    }
    const bool turned = !lv_obj_is_visible(first);
    if (!paged) {
        if (turned || s_at_ends == cues) {
            std::printf("screen audit: FAIL %s, which never pages — a swipe up from %s turned it %s, the at-end cue %s\n", what, foot_words,
                        turned ? "yes" : "no", s_at_ends == cues ? "silent" : "heard");
            return false;
        }
        return true;
    }
    Swipe(kW / 2, dt::kSpacingMd, dt::kSpacingMd + 2 * dt::kTouchSwipeDistance);
    const bool back_again = lv_obj_is_visible(first);
    if (!turned || !back_again) {
        std::printf("screen audit: FAIL %s's swipe — up from %s turned %s, down from the glass's top turned back %s\n", what, foot_words,
                    turned ? "yes" : "no", back_again ? "yes" : "no");
        return false;
    }
    return true;
}

// The settings, on the first page with the ring on its first stop, Sound: a swipe up turns to page 2 and the ring goes to a stop that
// page shows, never left on one it hides (STICKY_AGENT_DECK §4.7).
bool SwipeMovesRing(const char *what)
{
    lv_group_t *group = lvgl_display::Group();
    lv_obj_t *first = lv_group_get_obj_by_index(group, 0);
    router::Ring(first);
    Settle();
    Swipe(kW / 2, kSwipeFar, kSwipeNear);
    lv_obj_t *now = lv_group_get_focused(group);
    const bool moved = !lv_obj_is_visible(first) && now != nullptr && now != first && lv_obj_is_visible(now);
    Swipe(kW / 2, kSwipeNear, kSwipeFar);
    router::ClearRing();
    Settle();
    if (!moved) {
        std::printf("screen audit: FAIL %s — a swipe up from its first stop left the ring on a stop the new page hides\n", what);
    }
    return moved;
}

// Every paged list of the deck turns on a swipe begun anywhere on it, not only on its rows: the settings' rows (two pages), the Wi-Fi
// page's facts (five a page, six facts) and the needs-you list, which never pages. Run before the audit pages them. A failure here
// fails the audit: it is a check of the firmware, not a measure.
int CheckListSwipes()
{
    struct List { const char *route, *what, *first, *foot; bool paged; void (*state)(); };
    const List lists[] = {{flow::kRouteSettings, "the settings", "Sound", "Back", true, DeckState},
                          {flow::kRouteWifi, "the Wi-Fi page's facts", "192.168.1.42", "Back", true, DeckState},
                          {flow::kRouteWaiting, "the needs-you list", "web-shop", "Dismiss", false, WaitingState}};
    bool ok = true;
    for (const List &l : lists) {
        HomeAt(l.state);
        if (router::PushRoute(l.route) != ESP_OK) {
            std::printf("screen audit: FAIL %s did not open\n", l.route);
            ok = false;
            continue;
        }
        Settle();
        ok = ListScreenSwipes(l.what, l.first, l.foot, l.paged) && ok;
        if (std::strcmp(l.route, flow::kRouteSettings) == 0) ok = SwipeMovesRing(l.what) && ok;
        router::PopToRoot();
        Settle();
    }
    if (ok) std::printf("screen audit: a swipe begun anywhere turns the settings and the Wi-Fi page's facts both ways, and the needs-you list answers it at its end\n");
    return ok ? 0 : 1;
}

// The folders the audit writes, with last run's views taken away, as this run may not have them all.
void PrepareOutput()
{
    mkdir("build/host/audit", 0755);
    mkdir("build/host/audit/rings", 0755);
    for (const std::string folder : {"build/host/audit/", "build/host/audit/rings/"}) {
        if (DIR *dir = opendir(folder.c_str())) {
            while (const dirent *e = readdir(dir)) {
                const std::string file = e->d_name;
                if (file.size() > 4 && file.compare(file.size() - 4, 4, ".png") == 0) {
                    std::remove((folder + file).c_str());
                }
            }
            closedir(dir);
        }
    }
    mkdir(".cache", 0755);
    mkdir(".cache/harness", 0755);
    mkdir(".cache/harness/proxies", 0755);
}

}  // namespace

int main()
{
    if (!StartLvgl()) return 1;
    if (ui::Start() != ESP_OK || router::Init() != ESP_OK) {
        std::printf("screen audit: ui or the router did not start\n");
        return 1;
    }
    MapFaces();
    FindOffsetCb();
    // A measure that misreads a known layout would misread every screen.
    if (CheckFixture() != 0 || CheckRingFixture() != 0 || CheckDisabledFixture() != 0 || CheckRoomFixture() != 0) return 1;
    PrepareOutput();

    // The deck as the firmware starts it: home claimed and its routes registered in a kBoardUp step, then the app's home as the root,
    // which opens on the startup screen. The deck's elapsed words count on LVGL's tick, which the audit drives.
    agent_deck::Install();
    app_hooks::Seal();
    app_hooks::RunBoot(app_hooks::Phase::kBoardUp);
    model::SetClock(nullptr);
    if (router::SetRoot(screen_home::Make()) != ESP_OK) {
        std::printf("screen audit: the deck's home did not build\n");
        return 1;
    }
    Settle();
    Screen("startup");  // within its 2 s hold
    deck::home::HandOver();
    Settle();
    if (CheckListSwipes() != 0) return 1;  // on each list's first page, before the audit pages it
    AuditHome();
    AuditScreens();
    AuditStatusBlock();
    AuditOverlays();
    router::PopToRoot();
    Settle();

    CheckAcross();
    WriteJson(".cache/harness/proxies/ui-designer.json", "ui-designer", s_metrics);
    WalkRoutes();
    int outside = 0;
    for (const Metric &m : s_metrics) outside += !m.ok;
    std::printf("screen audit: %zu views, %zu metrics, %d outside their range (reported, never failed) — "
                ".cache/harness/proxies/ui-designer.json, build/host/audit/\n",
                s_views.size(), s_metrics.size(), outside);
    return 0;
}
