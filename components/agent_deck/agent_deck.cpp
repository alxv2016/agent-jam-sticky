// The agent deck: Claude Code's desk companion on the Sticky's glass — the startup screen and the carousel that own home, the needs-you list, a
// permission request, a question, the page of a request closed elsewhere, the settings and the Wi-Fi page, fed by the link to the bridge on
// the cable and the radio (STICKY_AGENT_DECK). It claims home with app_hooks and registers its routes in a kBoardUp step (APP_ARCHITECTURE §3, §4, §7).

#include "app_hooks.h"
#include "answer_screens.h"
#include "closed_page.h"
#include "deck_flow.h"
#include "deck_idle.h"
#include "deck_link.h"
#include "deck_mock.h"
#include "deck_model.h"
#include "deck_rules.h"
#include "deck_store.h"
#include "deck_wifi.h"
#include "devices.h"
#include "home_screen.h"
#include "lvgl.h"
#include "lvgl_display.h"
#include "net_server/net_server.h"
#include "router/router.h"
#include "settings_screen.h"
#include "sounds.h"
#include "uart_line/uart_line.h"
#include "waiting_screen.h"
#include "wifi_screen.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace agent_deck {
namespace {

constexpr const char *kTag = "agent_deck";

std::unique_ptr<router::Screen> ClosedRoute(const char *param)
{
    if (param != nullptr && std::strcmp(param, "answered") == 0) {
        return ClosedScreen(true);
    }
    if (param != nullptr && std::strcmp(param, "timed-out") == 0) {
        return ClosedScreen(false);
    }
    return nullptr;
}

constexpr router::Route kRoutes[] = {
    {flow::kRouteWaiting, router::NoParam<WaitingScreen>},
    {flow::kRouteRequest, RequestScreen},
    {flow::kRouteQuestion, QuestionScreen},
    {flow::kRouteClosed, ClosedRoute},
    {flow::kRouteSettings, router::NoParam<SettingsScreen>},
    {flow::kRouteWifi, router::NoParam<WifiScreen>},
};

rules::EventHeard s_heard;
rules::EventSound s_playing = rules::EventSound::kNone;
uint32_t s_playing_since_ms = 0;

devices::sound::Word WordOf(rules::EventSound sound)
{
    switch (sound) {
    case rules::EventSound::kAttention: return devices::sound::Word::kAttention;
    case rules::EventSound::kUsageLimit: return devices::sound::Word::kUsageLimit;
    case rules::EventSound::kLinkUp: return devices::sound::Word::kLinkUp;
    case rules::EventSound::kAgentStart:
    case rules::EventSound::kNone: break;
    }
    return devices::sound::Word::kAgentStart;
}

// The deck's event sounds, from every change wherever the glass is: a lower one never cuts a higher one still sounding, so a
// snapshot's agents starting do not drown the link coming up (DESIGN → Motion → Sound; STICKY_AGENT_DECK §6). The sound
// setting mutes them with the rest. On standby another deck is the active one, so this one's news is silent, as its mascot is.
void SoundChange(const model::Change &change)
{
    const model::Agent *agent = change.event == model::Event::kAgent ? model::FindAgent(static_cast<uint16_t>(change.id)) : nullptr;
    const rules::EventSound next =
        rules::EventSoundFor(change.event, change.id, change.added, change.was, agent != nullptr ? agent->state : model::AgentState::kIdle,
                             !model::LinkUp() || lv_tick_elaps(model::LinkedMs()) < rules::kSnapshotQuietMs,
                             model::GetUsage().limit != model::Limit::kNone, s_heard);
    if (model::Standby() != model::StandbyPage::kNone) {
        return;  // heard, so the news is current when standby ends, and not sounded
    }
    const uint32_t now = lv_tick_get();
    const uint32_t playing_ms =
        s_playing == rules::EventSound::kNone ? 0 : devices::sound::LengthMs(devices::sound::SoundOf(WordOf(s_playing)));
    if (!rules::EventSoundCuts(next, s_playing, lv_tick_diff(now, s_playing_since_ms), playing_ms)) {
        return;
    }
    s_playing = next;
    s_playing_since_ms = now;
    devices::Play(WordOf(next));
}

// A request answered in the terminal while home or the needs-you list is on view: its closed page, `Answered` / `in the terminal`,
// with the spin, then back to what it covered (the person, 2026-11-29; STICKY_AGENT_DECK §4.6). A request on view shows its own;
// over the settings, the Wi-Fi page or a sheet nothing interrupts. Pushed after the change has gone round, never inside it.
void ShowAnsweredElsewhere(void *)
{
    if (!router::OverlayOpen() && (home::OnView() || WaitingOnView())) {
        router::PushRoute(flow::kRouteClosed, "answered");
    }
}

// The sound setting is the whole buzzer's: off mutes every sound the glass makes, the press tick included (STICKY_AGENT_DECK §4.7).
void OnModel(const model::Change &change, void *)
{
    if (change.event == model::Event::kRequestClosed && change.reason == model::CloseReason::kAnsweredElsewhere) {
        lv_async_call(ShowAnsweredElsewhere, nullptr);
    }
    if (change.event == model::Event::kSound) {
        devices::SetMuted(!model::SoundOn());
    }
    if (change.event == model::Event::kSettings) {
        lvgl_display::SetInverted(model::InvertOn());  // a no-op unless Invert screen is what changed
    }
    SoundChange(change);
}

// A kBoardUp step, before anything is drawn: the settings kept, so the first frame shows them (STICKY_AGENT_DECK §11); the routes
// reachable by the time home is (APP_ARCHITECTURE §3); the buzzer and the glass following Sound and Invert screen from then on.
// The deck's time for its elapsed words: esp_timer's, which runs on through light sleep, where LVGL's tick stands still
// (STICKY_AGENT_DECK §13).
uint32_t MonotonicMs()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void AddRoutes()
{
    store::Load();
    model::SetClock(MonotonicMs);
    devices::SetMuted(!model::SoundOn());
    lvgl_display::SetInverted(model::InvertOn());  // before the first frame, so it is drawn as kept
    if (model::Subscribe(OnModel, nullptr) == 0) {
        ESP_LOGE(kTag, "no room to follow the sound setting: the buzzer stays as it is");
    }
    if (router::AddRoutes({kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0])}) != ESP_OK) {
        ESP_LOGE(kTag, "the deck's routes were refused: its screens open nothing");
    }
}

// --- The battery and the settings kept (STICKY_AGENT_DECK §11) -------------------------------------------------------------------------

// How often the gauge is read: the percent moves about 1 % in a few minutes of use, and the charger's state shows within this.
constexpr uint32_t kBatteryReadMs = 30 * 1000;

// On LVGL's task: the gauge's percent and the charger's state into the model. While the mock day plays, its own readings stand.
void ReadBattery(lv_timer_t *)
{
    if (mock::Playing()) {
        return;
    }
    devices::Battery reading;
    if (devices::ReadBattery(&reading) != ESP_OK) {
        return;  // no gauge, or a read missed: the last reading stands, or `--%`
    }
    model::SetBattery({reading.percent, reading.charging});
}

// A kReady step: the settings watched and written as they change, the battery read now and every kBatteryReadMs.
void StartKeeping()
{
    lvgl_display::Lock();
    const bool watched = store::Watch();
    lv_timer_t *battery = lv_timer_create(ReadBattery, kBatteryReadMs, nullptr);
    if (battery != nullptr) {
        ReadBattery(battery);
    }
    lvgl_display::Unlock();
    if (!watched) {
        ESP_LOGE(kTag, "the settings are not kept: no observer or timer to give");
    }
    if (battery == nullptr) {
        ESP_LOGE(kTag, "no timer for the battery: it reads --%%");
    }
}

// --- The link to the bridge on the cable (STICKY_AGENT_DECK §10) and over Wi-Fi (STICKY_AGENT_DECK §12.7) ------------------------------

// A line from the cable or a session over Wi-Fi, copied off the reader's task into PSRAM, for LVGL's task to take: the link's records, or
// the console's `mock`, which starts the made-up day for the bench (STICKY_AGENT_DECK §10.4).
struct Incoming {
    char *text;  // heap_caps_malloc'd in PSRAM; wiped and freed once taken
    size_t len;
    bool mock;
};

// THE CABLE WINS (STICKY_AGENT_DECK §12.7; rules::LinkOnCable): the bridge is on the cable while a line of its came there within
// kBridgeSeenUs — the USB host alone is no sign, the CH343P shows one for any computer.
constexpr int64_t kBridgeSeenUs = 5 * 1000 * 1000;
std::atomic<int64_t> s_cable_heard_us{0};  // esp_timer at the bridge's last line on the cable, on uart_line's task
std::atomic<int64_t> s_wifi_up_us{0};      // esp_timer as the session over Wi-Fi came up, on the server's task
std::atomic<bool> s_session{false};

bool OnCable()
{
    return rules::LinkOnCable(s_cable_heard_us.load(), esp_timer_get_time(), kBridgeSeenUs, s_session.load(), s_wifi_up_us.load());
}

// The link the hello names, as a line now would go: set every drain and before each line, so a hello the deck says by itself — the bridge
// lost, the session over — names the link it goes on.
void NameLink()
{
    link::SetLink(OnCable() ? "usb" : "wifi");
}
constexpr size_t kIncomingDepth = 32;  // a snapshot's burst, as the deck's
constexpr uint32_t kDrainMs = 20;
QueueHandle_t s_incoming = nullptr;

// A line can carry the bridge's Wi-Fi password or pairing key: every copy is wiped before it is freed (STICKY_AGENT_DECK §10.1).
void WipeAndFree(char *text, size_t len)
{
    volatile char *wipe = text;
    for (size_t i = 0; i < len; ++i) {
        wipe[i] = '\0';
    }
    heap_caps_free(text);
}

// On uart_line's reader task, which only copies (uart_line.h), or the server's: the line into PSRAM and onto the queue for LVGL's task.
void Hand(const char *line, size_t len, bool mock)
{
    if (s_incoming == nullptr) {
        return;
    }
    char *copy = static_cast<char *>(heap_caps_malloc(len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (copy == nullptr) {
        ESP_LOGW(kTag, "a line from the bridge dropped: no memory for its copy");
        return;
    }
    std::memcpy(copy, line, len);
    copy[len] = '\0';
    const Incoming in{copy, len, mock};
    if (xQueueSend(s_incoming, &in, 0) != pdTRUE) {
        // A burst past the queue: the record is lost until the bridge's next snapshot, after its hello or a lost link.
        WipeAndFree(copy, len + 1);
        ESP_LOGW(kTag, "a line from the bridge dropped: the queue is full");
    }
}

void OnLinkLine(char *line, size_t len)
{
    s_cable_heard_us.store(esp_timer_get_time());
    Hand(line, len, false);
}

// On the server's task: an authenticated session's line, only the link's records — on the cable the console shares the line, here
// nothing else may come.
void OnSessionLine(const char *line, size_t len)
{
    const size_t prefix = std::strlen(link::kPrefix);
    if (len <= prefix || std::strncmp(line, link::kPrefix, prefix) != 0) {
        return;
    }
    // Asleep, the bridge's pings are dropped here: each would wake LVGL's task for nothing, and in a minute they would fill the queue
    // the next request needs. LVGL's tick stands still while it sleeps, so the link is not taken for gone (STICKY_AGENT_DECK §13).
    if (idle::Asleep() && rules::IsPing(line + prefix, len - prefix)) {
        return;
    }
    Hand(line + prefix, len - prefix, false);
}

void OnSession(bool up)
{
    if (up) {
        s_wifi_up_us.store(esp_timer_get_time());
    }
    s_session.store(up);
}

void OnMockWord(char *line, size_t len)
{
    Hand(line, len, true);
}

// On LVGL's task: every line queued since the last look, in order, each wiped once taken.
void Drain(lv_timer_t *)
{
    NameLink();
    Incoming in{};
    while (xQueueReceive(s_incoming, &in, 0) == pdTRUE) {
        if (in.mock) {
            if (!mock::Start()) {
                ESP_LOGE(kTag, "the mock day did not start");
            }
        } else {
            NameLink();  // a hello this line asks for names the link it came on
            if (!link::Take(in.text, in.len)) {
                ESP_LOGW(kTag, "a line from the bridge not taken: its CRC, its JSON or its type is wrong");
            }
        }
        WipeAndFree(in.text, in.len + 1);
    }
}

bool SendLine(const char *line, size_t len)
{
    return OnCable() ? uart_line::WriteLine(line, len) : net_server::write_line(line, len);
}

void OnDecision(uint32_t id, bool allow)
{
    link::Decided(id, allow);
}

void OnAnswer(uint32_t id, uint8_t part, uint8_t chosen)
{
    link::Answered(id, part, chosen);
}

// The standby page's Connect: `use` on the link. With no link up, the service's `use` raised on mDNS instead, which the bridge's browse
// watches (STICKY_AGENT_DECK §12.7). Unanswered, the page's 15 s wait ends it as timed out (model::kConnectWaitMs).
void OnConnect()
{
    if (!link::Up()) {
        if (!wifi::RaiseUse()) {
            ESP_LOGW(kTag, "Connect: no link and no service on the network to raise");
        }
        return;
    }
    if (!link::Use()) {
        ESP_LOGW(kTag, "Connect: the line to the bridge could not be written");
    }
}

// The deck's id, as its hello and its host name give it: its Wi-Fi MAC's last two bytes in hex.
void DeckId(char *out, size_t size)
{
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    std::snprintf(out, size, "%02x%02x", mac[4], mac[5]);
}

// A kReady step: the cable's line, the link's hello and its timer. The deck shows the real link from boot: "Connecting…" until the bridge
// answers (STICKY_AGENT_DECK §10).
//
// The readers join the line last, once the drain runs: a line is never queued with nobody to take it.
void StartLink()
{
    s_incoming = xQueueCreate(kIncomingDepth, sizeof(Incoming));
    if (s_incoming == nullptr || uart_line::Start() != ESP_OK) {
        ESP_LOGE(kTag, "no line to the bridge: the deck shows what the model holds");
        return;
    }
    char id[8];
    DeckId(id, sizeof(id));
    lvgl_display::Lock();
    model::SetListeners(OnDecision, OnAnswer);
    model::SetConnectListener(OnConnect);
    const bool timer = lv_timer_create(Drain, kDrainMs, nullptr) != nullptr;
    const bool linked = link::Init(SendLine, {id, "sticky", "usb"});
    lvgl_display::Unlock();
    if (!timer || !linked) {
        ESP_LOGE(kTag, "the link did not start: the deck shows what the model holds");
        return;
    }
    if (uart_line::AddReader(link::kPrefix, OnLinkLine) != ESP_OK || uart_line::AddReader("mock", OnMockWord) != ESP_OK) {
        ESP_LOGE(kTag, "no room on the line for the bridge's records: the deck shows what the model holds");
        return;
    }
    ESP_LOGI(kTag, "link: deck %s says hello on the cable", id);
}

// --- Wi-Fi (STICKY_AGENT_DECK §12) ----------------------------------------------------------------------------------------------------------

// A kReady step, after the link: the radio's driver and the network kept, then under the lock the page's asks and the bridge's answers,
// and the network rejoined if the switch is on.
void StartWifi()
{
    char id[8];
    DeckId(id, sizeof(id));
    wifi::Prepare(id);
    wifi::SetSession(OnSessionLine, OnSession);
    lvgl_display::Lock();
    wifi::Start();
    lvgl_display::Unlock();
}

// --- Auto sleep (STICKY_AGENT_DECK §13) ----------------------------------------------------------------------------------------------------

// Work for LVGL's task while the deck sleeps: a line queued from the cable or the session, or the radio's news.
bool WorkWaiting()
{
    return (s_incoming != nullptr && uxQueueMessagesWaiting(s_incoming) > 0) || wifi::WantsLvgl();
}

bool BridgeOnCable()
{
    const int64_t heard = s_cable_heard_us.load();
    return heard != 0 && esp_timer_get_time() - heard < kBridgeSeenUs;
}

// A kReady step, after the link and the radio: the quiet looked at, and on battery the deck light-sleeps after it.
void StartIdle()
{
    lvgl_display::Lock();
    idle::Start(WorkWaiting, BridgeOnCable);
    lvgl_display::Unlock();
}

}  // namespace

void Install()
{
    app_hooks::ClaimHome({home::Create, home::Enter, home::Exit, home::Covered});
    app_hooks::OnBoot(app_hooks::Phase::kBoardUp, AddRoutes);
    app_hooks::OnBoot(app_hooks::Phase::kReady, StartKeeping);
    app_hooks::OnBoot(app_hooks::Phase::kReady, StartLink);
    app_hooks::OnBoot(app_hooks::Phase::kReady, StartWifi);
    app_hooks::OnBoot(app_hooks::Phase::kReady, StartIdle);
}

}  // namespace agent_deck
