// The deck's home (STICKY_AGENT_DECK §4): the startup screen for `motion.startup-hold`, then the carousel — the overview, then one page per
// agent in the deck's order — that turns by its page dots, opened with OK, and by a sideways swipe, both wrapping round. One mascot stands in the place
// the home view puts it, in front of every element, playing its state's move; the foot (link, Wi-Fi, sound, settings, power) and the page dots
// persist as pages change; everything else is the page's and is built again from the model whenever a record or a page turn changes it.

#include "home_screen.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <new>

#include "deck_clock.h"
#include "deck_flow.h"
#include "deck_model.h"
#include "deck_rules.h"
#include "deck_stage.h"
#include "deck_store.h"
#include "deck_ui.h"
#include "design_tokens.h"
#include "in_psram.h"
#include "lvgl_display.h"
#include "off_frame.h"
#include "power_leave.h"
#include "router/router.h"
#include "ui.h"
#include "widgets/widgets.h"

extern "C" const lv_image_dsc_t agent_deck_logo;

namespace agent_deck::home {
namespace {

using namespace layout;
using model::Agent;
using model::AgentState;
using ui::Type;
using widgets::MascotMove;

// How often the page counts its state's time on and looks at the clock: DESIGN's self-update, the floor for anything that updates by itself;
// the clock itself changes once a minute (motion.clock-tick).
constexpr uint32_t kTickMs = design_tokens::kMotionSelfUpdateDelayMs;

class Home {
public:
    Home() = default;
    Home(const Home &) = delete;
    Home &operator=(const Home &) = delete;
    ~Home() { Exit(); }
    void Create(lv_obj_t *root, lv_group_t *group);
    void Enter();
    void Exit();
    void Covered(bool covered);
    bool OnView() const
    {
        const bool dots_open = group_ != nullptr && lv_group_get_editing(group_) && lv_group_get_focused(group_) == dots_stop_;
        return active_ && !covered_ && splash_ == nullptr && !dots_open;
    }
    Probe Look() const;
    void HandOver();
    void Rest(bool on);

private:
    // --- The startup screen ---------------------------------------------------------------------------------------------------
    void BuildSplash();
    static void OnHold(lv_timer_t *t);

    // --- The carousel -----------------------------------------------------------------------------------------------------------
    void BuildCarousel();
    void Activate();
    void BuildFoot();
    void Refresh(bool turned);
    bool OrderPages(bool turned);
    void BuildOverview();
    void BuildAgent(const Agent &agent);
    void BuildStandby();
    lv_obj_t *BuildChip(const char *text, bool control);
    void BuildWindow(lv_obj_t *column, const char *word, int pct, int32_t resets_min, bool lead, Type figure, bool known);
    void PlaceStop(lv_obj_t *over);
    void UpdateDots();
    void UpdateMascot(bool turned);
    void UpdateLink();
    void TurnTo(int page);
    int Pages() const { return static_cast<int>(pages_count_) + 1; }
    const Agent *CurrentAgent() const;

    // --- Events --------------------------------------------------------------------------------------------------------------------
    static void OnModel(const model::Change &change, void *user);
    void Heard(const model::Change &change);
    static void OnTick(lv_timer_t *t);
    static void OnSwipe(int32_t dir, void *user);
    void TurnBy(int step);
    static void OnDotsClicked(lv_event_t *e);
    static void OnDotsKey(lv_event_t *e);
    static void OnDotsCancel(lv_event_t *e);
    static void OnDotsDefocused(lv_event_t *e);
    static void OnStopClicked(lv_event_t *e);
    static void OnOpenWaiting(lv_event_t *);
    static void OnReview(lv_event_t *e);
    static void OnConnect(lv_event_t *e);
    static void ConnectNow(void *);
    static void OnWifi(lv_event_t *);
    static void OnSettings(lv_event_t *);
    static void OnPower(lv_event_t *);
    static void OnSound(lv_event_t *e);

    lv_obj_t *root_ = nullptr;
    lv_group_t *group_ = nullptr;
    bool carousel_ = false;
    bool active_ = false;
    bool covered_ = false;
    Stage stage_;

    // The startup screen.
    lv_obj_t *splash_ = nullptr;
    lv_timer_t *hold_ = nullptr;
    // The startup screen's hold: the mascot's hello — one hand's wave — and never less than `motion.startup-hold`, counted from the
    // screen's first frame on the glass (the person, 2026-11-26: it waves before it goes home).
    uint32_t hold_left_ms_ = std::max<uint32_t>(design_tokens::kMotionStartupHoldDelayMs, widgets::kMascotHelloMs);
    bool splash_drawn_ = false;  // the startup screen's first frame has reached the glass: the wave and its hold may begin
    void BeginWave();
    static void OnSplashDrawn(lv_event_t *e);
    uint32_t hold_began_ = 0;

    // The carousel's persistent parts.
    lv_obj_t *page_ = nullptr;
    lv_obj_t *stop_ = nullptr;
    lv_obj_t *dots_stop_ = nullptr;  // the page dots as a stop: OK opens them, UP and DOWN turn the pages, OK closes them
    uint16_t dots_opened_id_ = 0;    // the page on view when OK opened the dots, by its agent (0 the overview): holding OK turns back to it
    lv_obj_t *content_ = nullptr;
    Clock clock_;
    lv_obj_t *dots_ = nullptr;
    int dots_count_ = 0;
    lv_obj_t *foot_ = nullptr;
    lv_obj_t *link_ = nullptr;
    lv_obj_t *sleep_ = nullptr;  // the sleep mark beside the link, shown while the deck sleeps (STICKY_AGENT_DECK §13)
    lv_obj_t *wifi_ = nullptr;
    lv_obj_t *sound_ = nullptr;
    lv_obj_t *settings_ = nullptr;
    lv_obj_t *power_ = nullptr;
    lv_timer_t *tick_ = nullptr;
    int subscription_ = 0;

    // The page on view and its parts, rebuilt by Refresh.
    int current_ = 0;                 // 0 the overview, else the agent page's place
    uint16_t current_id_ = 0;         // the agent on view, 0 for the overview
    std::array<uint16_t, model::kMaxAgents> pages_{};
    size_t pages_count_ = 0;
    lv_obj_t *chip_ = nullptr;
    lv_obj_t *chip_label_ = nullptr;
    lv_obj_t *review_ = nullptr;
    lv_obj_t *connect_ = nullptr;     // Connect, on the standby page
    bool standby_ = false;            // the page on view is the standby page
    lv_obj_t *control_ = nullptr;     // what OK presses on this page: the chip or Review, or nullptr
    uint32_t control_key_ = 0;        // which control showed last, so a new one is ringed as it appears
    // What the mascot has been told.
    MascotMove desired_ = MascotMove::kRest;
    bool desired_set_ = false;
    bool resting_ = false;  // the deck going to sleep, or asleep: the mascot at rest (STICKY_AGENT_DECK §13)
    MascotMove reaction_ = MascotMove::kRest;
    bool has_reaction_ = false;
    int last_five_ = -1;
};

Home &s_home = lvgl_display::InPsram<Home>();  // in PSRAM (lvgl_display::InPsram): the LVGL task's alone

// --- Building ---------------------------------------------------------------------------------------------------------------------

void Home::Create(lv_obj_t *root, lv_group_t *group)
{
    root_ = root;
    group_ = group;
    carousel_ = false;
    BuildSplash();
}

void Home::BuildSplash()
{
    splash_ = Bare(root_);
    lv_obj_set_ignore_layout(splash_, true);
    lv_obj_set_size(splash_, kGlassW, kGlassH);
    lv_obj_set_pos(splash_, 0, 0);
    // The mascot waving in the home view's place, so the screen hands over to home with the mascot where it stands.
    stage_.Build(splash_, kMascotX, kMascotY, kMascotCell);
    // Under it, centred: the logo, its line and the maker's name.
    // The logo and its line are one group; the maker's name stands apart under it, a group of its own.
    lv_obj_t *column = Column(splash_, dt::kSpacingContent);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_pos(column, dt::kSpacingEdge, kMascotY + kMascotH + dt::kSpacingLg);
    lv_obj_t *brand = Column(column, dt::kSpacingContent);
    lv_obj_set_flex_align(brand, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *logo = lv_image_create(brand);
    lv_image_set_src(logo, &agent_deck_logo);
    lv_obj_set_style_image_recolor(logo, ui::Level(dt::kColorTextPrimary), 0);
    lv_obj_set_style_image_recolor_opa(logo, LV_OPA_COVER, 0);
    lv_obj_set_clickable(logo, false);
    lv_obj_t *line = Words(brand, Type::kCaption, "Designed for Creators");
    MarginTop(line, dt::kSpacingMd);
    lv_obj_t *by = Words(column, Type::kTitle, "ALXV Labs");  // ux-exception: the maker's name, a proper noun
    StandUnder(brand, by, dt::kSpacingXl);
    stage_.ToFront();
}

void Home::OnSplashDrawn(lv_event_t *e)
{
    lv_display_remove_event_cb_with_user_data(static_cast<lv_display_t *>(lv_event_get_target(e)), OnSplashDrawn, nullptr);
    s_home.splash_drawn_ = true;
    if (s_home.active_ && !s_home.carousel_) {
        s_home.BeginWave();
    }
}

void Home::BeginWave()
{
    if (hold_ != nullptr) {
        return;
    }
    if (stage_.Move() == MascotMove::kRest) {
        stage_.Play(MascotMove::kHello);  // the deck's entrance: one hand's wave, then rest
    }
    hold_began_ = lv_tick_get();
    hold_ = lv_timer_create(OnHold, hold_left_ms_ > 0 ? hold_left_ms_ : 1, nullptr);
    lv_timer_set_repeat_count(hold_, 1);
}

void Home::OnHold(lv_timer_t *t)
{
    lv_timer_delete(t);
    s_home.hold_ = nullptr;
    s_home.hold_left_ms_ = 0;
    s_home.HandOver();
}

void Home::HandOver()
{
    if (carousel_) {
        return;
    }
    if (hold_ != nullptr) {
        lv_timer_delete(hold_);
        hold_ = nullptr;
    }
    hold_left_ms_ = 0;
    stage_.Stop();
    BuildCarousel();
    lvgl_display::RequestFull();  // the startup screen leaves no ghost of its logo: the carousel is the next full frame
    if (active_) {
        Activate();
    }
}

// The carousel on top: what it hears and counts runs, and the page is built from the model — on the agent a request sent it back to, when one did.
void Home::Activate()
{
    subscription_ = model::Subscribe(OnModel, this);
    stage_.Start();
    stage_.SetHeard(model::SoundOn());
    if (sound_ != nullptr) {
        // Home heard nothing while a screen stood over it: the foot's toggle follows the setting Settings may have changed.
        lv_obj_set_state(sound_, LV_STATE_CHECKED, model::SoundOn());
    }
    tick_ = lv_timer_create(OnTick, kTickMs, this);
    // Back from a request: on the asking agent's page, the spin played if an answer was given there.
    const flow::Return back = flow::TakeReturn();
    bool turned = false;
    if (back.pending) {
        current_id_ = 0;
        for (size_t i = 0; i < model::AgentCount(); ++i) {
            if (model::AgentAt(i)->id == back.agent) {
                current_id_ = back.agent;
            }
        }
        turned = true;
        if (back.answered) {
            reaction_ = MascotMove::kSpin;
            has_reaction_ = true;
            desired_set_ = true;  // a spin, then the page's own move: not a page turned to
        }
    }
    control_key_ = 0;  // a control rings as home is entered
    model::StandbyTick();  // a Connect that ran out of time while another screen was up
    Refresh(turned && !back.answered);
}

// The carousel: everything that stays while pages change, then the first page.
void Home::BuildCarousel()
{
    lv_obj_delete(splash_);
    splash_ = nullptr;
    carousel_ = true;
    page_ = widgets::MakeSwipePage(root_, kGlassW, kGlassH, OnSwipe, this);
    // The walk's stops, in the order UP and DOWN reach them, wrapping: the page's own stop, the page dots, then the foot's icons — never
    // through every page; OK opens the dots, UP and DOWN then turn the pages, OK closes them (the person, 2026-11-27).
    stop_ = Bare(page_);
    lv_obj_set_ignore_layout(stop_, true);
    lv_obj_set_style_radius(stop_, dt::kRoundedLg, 0);
    ui::RingOutside(stop_);
    lv_group_add_obj(group_, stop_);
    lv_obj_add_event_cb(stop_, OnStopClicked, LV_EVENT_CLICKED, this);
    dots_stop_ = Bare(page_);
    lv_obj_set_ignore_layout(dots_stop_, true);
    lv_obj_set_style_radius(dots_stop_, dt::kRoundedLg, 0);
    ui::RingOutside(dots_stop_);
    // Open, the ring is the slider's: `spacing.stroke.edit`, `spacing.focus-offset` outside the dots, reaching 10 px, 6 px clear of the foot.
    ui::RingEditing(dots_stop_);
    lv_group_add_obj(group_, dots_stop_);
    lv_obj_add_event_cb(dots_stop_, OnDotsClicked, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(dots_stop_, OnDotsKey, LV_EVENT_KEY, this);
    lv_obj_add_event_cb(dots_stop_, OnDotsCancel, LV_EVENT_CANCEL, this);
    lv_obj_add_event_cb(dots_stop_, OnDotsDefocused, LV_EVENT_DEFOCUSED, this);
    lv_obj_remove_flag(dots_stop_, LV_OBJ_FLAG_CLICKABLE);  // the keys' alone: no tap target, a swipe turns pages by touch

    content_ = Bare(page_);
    lv_obj_set_ignore_layout(content_, true);
    lv_obj_set_size(content_, kGlassW, kGlassH);
    lv_obj_set_pos(content_, 0, 0);
    ui::LetRingOut(content_);

    clock_.Build(page_);
    BuildFoot();
    // The page's own stop takes the focus, with no ring; a page with nothing to press then hides it and hands the focus to the dots, or
    // with the overview alone to the foot's Wi-Fi icon (PlaceStop).
    lv_group_focus_obj(stop_);
    lv_obj_remove_state(stop_, LV_STATE_FOCUS_KEY);
    stage_.Build(page_, kMascotX, kMascotY, kMascotCell);
    stage_.SetHeard(model::SoundOn());
    stage_.ToFront();
}

// The foot: the bridge link, an indicator, on the left edge, and the sleep mark `spacing.md` to its right while the deck sleeps; the icon buttons — Wi-Fi, sound, Settings, then Power last — flush to the right
// edge, `spacing.sm` apart, the space between them.
void Home::BuildFoot()
{
    foot_ = Row(page_, dt::kSpacingContent);
    lv_obj_set_flex_align(foot_, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    ui::LetRingOut(foot_);
    lv_obj_t *marks = Row(foot_, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(marks, dt::kSpacingMd, 0);
    link_ = widgets::MakeLinkIndicator(marks, model::LinkUp());
    sleep_ = widgets::MakeSleepIndicator(marks);
    widgets::SetSleepIndicator(sleep_, resting_);
    lv_obj_t *buttons = Row(foot_, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_column(buttons, dt::kSpacingSm, 0);
    ui::LetRingOut(buttons);
    wifi_ = widgets::MakeIconButton(buttons, widgets::IconAction::kWifi, widgets::ButtonVariant::kTonal, "Open Wi-Fi");
    lv_obj_add_event_cb(wifi_, OnWifi, LV_EVENT_CLICKED, nullptr);
    sound_ = widgets::MakeToggleIconButton(buttons);
    lv_obj_set_state(sound_, LV_STATE_CHECKED, model::SoundOn());
    lv_obj_add_event_cb(sound_, OnSound, LV_EVENT_VALUE_CHANGED, this);
    settings_ = widgets::MakeIconButton(buttons, widgets::IconAction::kSettings, widgets::ButtonVariant::kTonal, "Open settings");
    lv_obj_add_event_cb(settings_, OnSettings, LV_EVENT_CLICKED, nullptr);
    power_ = widgets::MakeIconButton(buttons, widgets::IconAction::kPower, widgets::ButtonVariant::kTonal, "Turn off");
    lv_obj_add_event_cb(power_, OnPower, LV_EVENT_CLICKED, nullptr);
    lv_obj_align(foot_, LV_ALIGN_BOTTOM_LEFT, dt::kSpacingEdge, -kFootBottom);
    lv_obj_update_layout(page_);
}

// --- A page ------------------------------------------------------------------------------------------------------------------------

const Agent *Home::CurrentAgent() const
{
    return current_id_ != 0 ? model::FindAgent(current_id_) : nullptr;
}

// The state chip, centred across the glass: a row the glass's width holds it, so its words changing keeps it centred. A control joins no
// focus group of its own: the page's one stop stands over it (PlaceStop), so the walk's order stays the page's.
lv_obj_t *Home::BuildChip(const char *text, bool control)
{
    lv_obj_t *chip = StateChip(content_, text, control);
    if (control) {
        lv_group_remove_obj(chip);
        lv_obj_add_event_cb(chip, OnOpenWaiting, LV_EVENT_CLICKED, nullptr);
    }
    chip_label_ = lv_obj_get_child(chip, 0);
    return chip;
}

// A usage window: its word and share in `title` or `caption`, the bar `spacing.xs` under them, the reset line right-aligned in quiet words.
void Home::BuildWindow(lv_obj_t *column, const char *word, int pct, int32_t resets_min, bool lead, Type figure, bool known)
{
    lv_obj_t *row = Row(column);
    lv_obj_set_style_pad_column(row, dt::kSpacingSm, 0);
    Words(row, figure, word);
    char share[8];
    if (known && pct >= 0) {
        std::snprintf(share, sizeof share, "%d%%", pct > 100 ? 100 : pct);
    } else {
        std::snprintf(share, sizeof share, "--%%");
    }
    Words(row, figure, share);
    widgets::ProgressBar bar = widgets::MakeProgressBar(column, dt::kSpacingContent, lead);
    widgets::SetProgress(bar, known && pct >= 0 ? pct : 0);
    MarginTop(bar.root, dt::kSpacingXs);
    char resets[24];
    rules::FormatReset(resets, sizeof resets, known ? resets_min : -1);
    if (resets[0] != '\0') {
        lv_obj_t *line = Quiet(column, resets, Fit::kWrap);
        lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_RIGHT, 0);
        MarginTop(line, dt::kSpacingXs);
    }
}

void Home::BuildOverview()
{
    int needs = 0, working = 0, done = 0;
    for (size_t i = 0; i < model::AgentCount(); ++i) {
        const Agent *a = model::AgentAt(i);
        needs += a->state == AgentState::kNeedsYou;
        working += a->state == AgentState::kWorking;
        done += a->state == AgentState::kDone;
    }
    const rules::Chip say = rules::ChipFor(needs, working, done, model::LinkUp(), model::QueueCount() > 0);
    chip_ = nullptr;
    control_ = nullptr;
    if (say.shown) {
        chip_ = BuildChip(say.text, say.control);
        control_ = say.control ? chip_ : nullptr;
    }
    lv_obj_t *column = Column(content_, dt::kSpacingContent);
    lv_obj_set_pos(column, dt::kSpacingEdge, kFactsTop);
    const model::Usage &usage = model::GetUsage();
    const bool known = model::UsageKnown();
    BuildWindow(column, "Usage", usage.five_hour_pct, usage.five_hour_resets_min, true, Type::kTitle, known);
    const uint32_t before = lv_obj_get_child_count(column);
    BuildWindow(column, "Weekly", usage.seven_day_pct, usage.seven_day_resets_min, false, Type::kCaption, known);
    MarginTop(lv_obj_get_child(column, static_cast<int32_t>(before)), dt::kSpacingSm);
    if (!known) {
        lv_obj_t *none = Quiet(column, "No plan data", Fit::kWrap);
        lv_obj_set_style_text_align(none, LV_TEXT_ALIGN_RIGHT, 0);
        MarginTop(none, dt::kSpacingXs);
    }
}

// The doing line: the last tool and its subject, or for a turn the plan's limit stopped the limit instead.
void FormatDoing(char *doing, size_t size, const Agent &agent)
{
    if (agent.limit != model::Limit::kNone && agent.state == AgentState::kDone) {
        std::snprintf(doing, size, "%s", agent.limit == model::Limit::kFiveHour ? "Usage limit"
                                         : agent.limit == model::Limit::kSevenDay ? "Weekly limit" : "Plan limit");
    } else {
        std::snprintf(doing, size, "%s", agent.detail);
    }
}

// A session: `Context 63%` in `title` over the lead bar, at the facts' top as the overview's Usage, its tokens
// right-aligned under it in quiet words, then the doing line `spacing.sm` on, where the overview's Weekly starts.
void SessionFacts(lv_obj_t *column, const Agent &agent, const char *tokens, const char *doing)
{
    lv_obj_t *row = Row(column);
    lv_obj_set_style_pad_column(row, dt::kSpacingSm, 0);
    Words(row, Type::kTitle, "Context");
    char share[8];
    if (agent.context_pct >= 0) {
        std::snprintf(share, sizeof share, "%d%%", agent.context_pct);
    } else {
        std::snprintf(share, sizeof share, "--%%");
    }
    Words(row, Type::kTitle, share);
    widgets::ProgressBar bar = widgets::MakeProgressBar(column, dt::kSpacingContent, true);
    widgets::SetProgress(bar, agent.context_pct >= 0 ? agent.context_pct : 0);
    MarginTop(bar.root, dt::kSpacingXs);
    if (tokens[0] != '\0') {
        lv_obj_t *line = Quiet(column, tokens, Fit::kWrap);
        lv_obj_set_style_text_align(line, LV_TEXT_ALIGN_RIGHT, 0);
        MarginTop(line, dt::kSpacingXs);
    }
    if (doing[0] != '\0') {
        MarginTop(Step(column, Type::kCaption, doing, widgets::MarqueeKey(kScopeHome, agent.id, 2)), dt::kSpacingSm);
    }
}

// A sub-agent: its tokens in quiet words, `18.4k tokens used`, `spacing.md` under its session's line — not its type, which the
// bridge most often gives as its name, the page's title already (the person, 2026-11-27).
void SubAgentFacts(lv_obj_t *column, const Agent &agent)
{
    if (agent.tokens == 0) {
        return;
    }
    char brief[12];
    rules::FormatTokens(brief, sizeof brief, agent.tokens);
    char words[24];
    std::snprintf(words, sizeof words, "%s tokens used", brief);
    MarginTop(Quiet(column, words), dt::kSpacingMd);
}

void Home::BuildAgent(const Agent &agent)
{
    const uint32_t seconds = agent.since_s + (model::NowMs() - model::AgentReceivedMs(agent.id)) / 1000;
    char state[40];
    rules::FormatState(state, sizeof state, agent.state, agent.limit != model::Limit::kNone && agent.state == AgentState::kDone, seconds);
    chip_ = BuildChip(state, false);
    // The agent's name above the state chip, centred, `spacing.sm` over it: a session's folder or a sub-agent's task.
    lv_obj_t *name = Step(content_, Type::kTitle, agent.name, widgets::MarqueeKey(kScopeHome, agent.id, 1), widgets::MarqueeAlign::kCentre);
    lv_obj_set_width(name, dt::kSpacingContent);
    lv_obj_update_layout(content_);
    lv_obj_set_pos(name, dt::kSpacingEdge, kChipTop - dt::kSpacingSm - lv_obj_get_height(name));

    lv_obj_t *column = Column(content_, dt::kSpacingContent);
    lv_obj_set_pos(column, dt::kSpacingEdge, kFactsTop);
    char doing[model::kDetailChars + 16] = {};
    FormatDoing(doing, sizeof doing, agent);
    // A sub-agent's doing line leads its facts; a session's follows its Context window, so that window stands where the
    // overview's Usage window does and the bar never shifts from one page to the next (the person, 2026-11-26).
    if (doing[0] != '\0' && agent.parent != 0) {
        Step(column, Type::kCaption, doing, widgets::MarqueeKey(kScopeHome, agent.id, 2));
    }
    const Agent *session = agent.parent != 0 ? model::FindAgent(agent.parent) : nullptr;
    if (session != nullptr) {
        char in[model::kNameChars + 8];
        std::snprintf(in, sizeof in, "in %s", session->name);
        MarginTop(Step(column, Type::kCaption, in, widgets::MarqueeKey(kScopeHome, agent.id, 3)), dt::kSpacingXs);
    }
    if (agent.parent == 0) {
        char tokens[24] = {};
        if (agent.tokens > 0) {
            char short_form[12];
            rules::FormatTokens(short_form, sizeof short_form, agent.tokens);
            std::snprintf(tokens, sizeof tokens, "%s tokens", short_form);
        }
        SessionFacts(column, agent, tokens, doing);
    } else {
        SubAgentFacts(column, agent);
    }
    // Review: only on a Needs you page with a request of its own queued, always in the same place, centred.
    review_ = nullptr;
    control_ = nullptr;
    if (agent.state == AgentState::kNeedsYou && model::OldestFor(agent.id) != nullptr) {
        review_ = widgets::MakeButton(content_, "Review", widgets::ButtonVariant::kAction, dt::kSpacingButtonWidth);
        lv_group_remove_obj(review_);  // the page's one stop stands over it
        lv_obj_set_pos(review_, (kGlassW - dt::kSpacingButtonWidth) / 2, kReviewTop);
        lv_obj_add_event_cb(review_, OnReview, LV_EVENT_CLICKED, this);
        control_ = review_;
    }
}

// The standby page (AGENT_DECK 4.13): this deck is not the active one. The state in the chip where every page's chip stands, the mascot idling in
// the home view's place, the line under it centred in black, Connect where Review stands — the action button, black, ringed as it appears — and the foot
// with no page dots: it is the one page.
void Home::BuildStandby()
{
    const model::StandbyPage page = model::Standby();
    chip_ = BuildChip(rules::StandbyChip(page), false);
    lv_obj_t *column = Column(content_, dt::kSpacingContent);
    lv_obj_set_pos(column, dt::kSpacingEdge, kFactsTop);
    lv_obj_t *words = Words(column, Type::kCaption, rules::StandbyWords(page), Fit::kWrap);
    lv_obj_set_style_text_align(words, LV_TEXT_ALIGN_CENTER, 0);
    connect_ = widgets::MakeButton(content_, "Connect", widgets::ButtonVariant::kAction, dt::kSpacingButtonWidth);  // the page's one call to action: black
    lv_group_remove_obj(connect_);  // the page's one stop stands over it
    lv_obj_set_pos(connect_, (kGlassW - dt::kSpacingButtonWidth) / 2, kReviewTop);
    lv_obj_add_event_cb(connect_, OnConnect, LV_EVENT_CLICKED, nullptr);
    control_ = nullptr;
    if (page == model::StandbyPage::kConnecting) {
        lv_obj_add_state(connect_, LV_STATE_DISABLED);  // waiting: the chip and the line say what is happening
    } else {
        control_ = connect_;
    }
}

// The page's one stop stands over its control, so the ring is the control's and the first press only shows it. A page with nothing to
// press has no stop: the dots say where the person is, and the walk is theirs and the foot's (the person, 2026-11-27; DESIGN → Layout
// → Paging). Hidden under the focus, the stop hands it to the dots, or with the overview alone to the foot's first icon. The dots take it
// with no ring: theirs shows only once a key moves to them (the person, 2026-11-27), never because a control they followed went away.
void Home::PlaceStop(lv_obj_t *over)
{
    lv_obj_t *next = Pages() >= 2 ? dots_stop_ : wifi_;
    const bool handing = over == nullptr && lv_group_get_focused(group_) == stop_;
    router::SetHiddenHandingFocus(stop_, over == nullptr, next);
    if (over == nullptr) {
        if (handing && next == dots_stop_ && lv_group_get_focused(group_) == dots_stop_) {
            lv_obj_remove_state(dots_stop_, LV_STATE_FOCUS_KEY);
        }
        return;
    }
    lv_obj_update_layout(page_);
    lv_area_t a;
    lv_obj_get_coords(over, &a);
    lv_obj_set_pos(stop_, a.x1, a.y1);
    lv_obj_set_size(stop_, lv_area_get_width(&a), lv_area_get_height(&a));
}

// The page dots, made again with every page and every record, never flipped in place: a pill's width follows its state, and a state changed
// before the dots' first frame is not laid out (the kit's page dots, widgets/page_dots.h).
void Home::UpdateDots()
{
    const int pages = Pages();
    if (dots_ != nullptr) {
        lv_obj_delete(dots_);
    }
    dots_ = widgets::MakePageDots(page_, pages, current_);
    dots_count_ = pages;
    lv_obj_set_ignore_layout(dots_, true);
    lv_obj_update_layout(page_);
    const int32_t dots_x = (kGlassW - lv_obj_get_width(dots_)) / 2;
    lv_obj_set_pos(dots_, dots_x, kDotsTop);
    lv_obj_set_hidden(dots_, pages < 2);  // a lone dot says nothing
    // Their stop: the dots' own box, so the ring stands `spacing.focus-offset` off them all round (the person, 2026-11-27: "the focus
    // offset should be even all around the dots"); closed, it is `spacing.sm` clear of the foot's icons.
    if (dots_stop_ != nullptr) {
        lv_obj_set_pos(dots_stop_, dots_x, kDotsTop);
        lv_obj_set_size(dots_stop_, lv_obj_get_width(dots_), dt::kSpacingPageDot);
        // Hidden, the walk skips it; hidden under the focus, open or not, it hands the focus to the page's stop, or with none to the
        // foot's Wi-Fi icon.
        router::SetHiddenHandingFocus(dots_stop_, pages < 2, control_ != nullptr ? stop_ : wifi_);
    }
}

void Home::UpdateLink()
{
    widgets::SetLinkIndicator(link_, model::LinkUp());
}

// The deck going to sleep: the mascot to its rest pose at once, so the glass keeps a still one; waking, the page's move from its start.
void Home::Rest(bool on)
{
    if (resting_ == on) {
        return;
    }
    resting_ = on;
    if (sleep_ != nullptr) {
        widgets::SetSleepIndicator(sleep_, on);  // drawn in the settling's full refresh, gone with the first frame awake
    }
    if (stage_.Built() && active_ && !covered_) {
        UpdateMascot(true);
    }
    if (!on && active_) {
        Refresh(false);   // waking: the elapsed words counted on through the sleep (model::NowMs), drawn now
        clock_.Update();  // and the clock read from the RTC now, not at the next tick
    }
}

// Which move the page's mascot plays, and how it gets there: a page turned to starts it from the beginning; a record on the page on view
// asks for it, the one playing finishing first; a reaction plays once between.
void Home::UpdateMascot(bool turned)
{
    MascotMove move = MascotMove::kIdle;
    bool previous = false;
    if (resting_) {
        move = MascotMove::kRest;  // the deck asleep: a still mascot, the glass's last frame (the person, 2026-11-27)
    } else if (standby_) {
        move = MascotMove::kIdleInPlace;  // the idle kept in its column, silent: no walk and no skip across Connect
    } else if (const Agent *agent = CurrentAgent()) {
        move = rules::AgentMove(agent->state, agent->background, agent->limit != model::Limit::kNone, (lv_tick_get() / 1000) % 2 != 0);
        previous = agent->background;
    } else {
        int needs = 0, working = 0;
        for (size_t i = 0; i < model::AgentCount(); ++i) {
            needs += model::AgentAt(i)->state == AgentState::kNeedsYou;
            working += model::AgentAt(i)->state == AgentState::kWorking;
        }
        move = rules::OverviewMove(needs, working);
    }
    stage_.SetPrevious(previous);
    stage_.SetHeard(model::SoundOn() && !standby_);
    if (turned || !desired_set_) {
        stage_.Play(move);
    } else if (has_reaction_) {
        stage_.React(reaction_, move);
    } else if (move != desired_) {
        stage_.Ask(move);
    }
    desired_ = move;
    desired_set_ = true;
    has_reaction_ = false;
}

// The pages: the overview, then the agents in the deck's order; the page on view stays on its agent when others come and go. On standby
// there is the one. Returns `turned`, or true when the agent on view left and the page that took its place is on view.
bool Home::OrderPages(bool turned)
{
    std::array<uint16_t, model::kMaxAgents> ids{}, parents{};
    const size_t n = model::AgentCount();
    for (size_t i = 0; i < n; ++i) {
        ids[i] = model::AgentAt(i)->id;
        parents[i] = model::AgentAt(i)->parent;
    }
    pages_count_ = standby_ ? 0 : rules::PageOrder(ids.data(), parents.data(), n, pages_.data());
    int found = -1;
    for (size_t i = 0; i < pages_count_; ++i) {
        if (pages_[i] == current_id_) {
            found = static_cast<int>(i) + 1;
        }
    }
    if (standby_) {
        current_ = 0;
        current_id_ = 0;
    } else if (current_id_ != 0 && found < 0) {
        current_ = std::min(current_, Pages() - 1);  // the agent left: the page that took its place, or the last
        current_id_ = current_ > 0 ? pages_[static_cast<size_t>(current_) - 1] : 0;
        turned = true;
    } else if (found >= 0) {
        current_ = found;
    } else {
        current_ = 0;
    }
    return turned;
}

// Everything the page says, from the model: the page's own objects built again, the dots, the stop, the mascot's move.
void Home::Refresh(bool turned)
{
    if (!carousel_) {
        return;
    }
    standby_ = model::Standby() != model::StandbyPage::kNone;
    turned = OrderPages(turned);
    lv_obj_clean(content_);
    chip_ = chip_label_ = review_ = connect_ = control_ = nullptr;
    if (standby_) {
        BuildStandby();
    } else if (const Agent *agent = CurrentAgent()) {
        BuildAgent(*agent);
    } else {
        BuildOverview();
    }
    UpdateDots();
    UpdateLink();
    PlaceStop(control_);
    stage_.ToFront();
    UpdateMascot(turned);
    clock_.Update();
    // A control rings as it appears: a page turned to, a request arriving. The key is which control, so the same one on the next record does not ring again.
    const uint32_t key = control_ == nullptr ? 0 : standby_ ? 0x30000u : (current_id_ == 0 ? 0x10000u : 0x20000u + current_id_);
    // Not while the dots are open: the person is turning pages, and the ring stays on the dots until OK closes them.
    const bool dots_open = lv_group_get_editing(group_) && lv_group_get_focused(group_) == dots_stop_;
    if (key != 0 && key != control_key_ && active_ && !covered_ && !dots_open) {
        // A finger that turned the page shows no ring (DESIGN → Focus and input: the ring is the buttons'); a page the keys turned, or a
        // request arriving by itself, rings its control as it appears.
        lv_indev_t *indev = lv_indev_active();
        if (indev != nullptr && lv_indev_get_type(indev) == LV_INDEV_TYPE_POINTER) {
            router::Focus(stop_);
        } else {
            router::Ring(stop_);
        }
    }
    if (standby_ && key == 0 && control_key_ != 0) {
        router::ClearRing();  // Connect is waiting: nothing to ring, and the page's own ring stays off
    }
    control_key_ = key;
}

// --- Turning pages -----------------------------------------------------------------------------------------------------------

void Home::TurnTo(int page)
{
    page = std::clamp(page, 0, Pages() - 1);
    current_ = page;
    current_id_ = page == 0 ? 0 : pages_[static_cast<size_t>(page) - 1];
    Refresh(true);
}

// The page dots work as the range slider does: OK opens them, UP and DOWN turn the pages, OK closes them, holding OK turns back to
// the page they opened on (the person, 2026-11-27; DESIGN → Focus and input). Only the keys reach them: the stop takes no tap.
void Home::OnDotsClicked(lv_event_t *e)
{
    Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    const bool open = !lv_group_get_editing(home->group_);
    lv_group_set_editing(home->group_, open);
    if (open) {
        home->dots_opened_id_ = home->current_id_;
    }
}

// Open, DOWN turns to the next page and UP to the one before, wrapping round: past the last page is the overview, before it the last
// (the person, 2026-11-27: "on the last dot it should wrap to the first").
void Home::OnDotsKey(lv_event_t *e)
{
    Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    const uint32_t key = lv_event_get_key(e);
    if (key != LV_KEY_DOWN && key != LV_KEY_UP) {
        return;
    }
    home->TurnBy(key == LV_KEY_DOWN ? 1 : -1);
}

// One page on or back, wrapping round; with the overview alone there is no other page, and `sound.at-end` says so.
void Home::TurnBy(int step)
{
    const int pages = Pages();
    if (pages < 2) {
        lvgl_display::PlayCue(lvgl_display::Cue::kAtEnd);
        return;
    }
    TurnTo((current_ + step + pages) % pages);
}

// Holding OK while the dots are open: back to the page they opened on (router::Escape's first link), found by its agent, since an
// agent leaving moves the pages after it; with that agent gone there is no page to go back to, and the page stays.
void Home::OnDotsCancel(lv_event_t *e)
{
    Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    const uint16_t id = home->dots_opened_id_;
    if (id == home->current_id_) {
        return;
    }
    for (int page = 0; page < home->Pages(); ++page) {
        if ((page == 0 ? 0 : home->pages_[static_cast<size_t>(page) - 1]) == id) {
            home->TurnTo(page);
            return;
        }
    }
}

// The focus leaving the dots — a tap elsewhere, the dots hidden under it — closes them, so the open ring never stays behind.
void Home::OnDotsDefocused(lv_event_t *e)
{
    Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    lv_group_set_editing(home->group_, false);
}

// OK on the page's stop presses its control, as a tap on it does; a page with none ticks and nothing more.
void Home::OnStopClicked(lv_event_t *e)
{
    Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    if (home->control_ != nullptr) {
        lv_obj_send_event(home->control_, LV_EVENT_CLICKED, nullptr);
    }
}

// A swipe left turns to the next page, right to the one before, wrapping round as the dots do.
void Home::OnSwipe(int32_t dir, void *user)
{
    static_cast<Home *>(user)->TurnBy(dir > 0 ? 1 : -1);
}

void Home::OnOpenWaiting(lv_event_t *)
{
    flow::OpenWaiting();
}

void Home::OnReview(lv_event_t *e)
{
    const Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    flow::OpenOldestOf(home->current_id_, false);
}

// Connect: asked on LVGL's next pass, since the page is rebuilt as the state changes and Connect's own click must not delete Connect.
void Home::OnConnect(lv_event_t *)
{
    lv_async_call(ConnectNow, nullptr);
}

void Home::ConnectNow(void *)
{
    model::ConnectPressed();
}

// The foot's icons open the Wi-Fi page and the settings (a press does nothing where a route is not registered); Power turns the deck off.
void Home::OnWifi(lv_event_t *)
{
    if (router::FindRoute(flow::kRouteWifi) != nullptr) {
        router::PushRoute(flow::kRouteWifi);
    }
}

void Home::OnSettings(lv_event_t *)
{
    if (router::FindRoute(flow::kRouteSettings) != nullptr) {
        router::PushRoute(flow::kRouteSettings);
    }
}

// Power turns the deck off at once, with no confirmation (the person, 2026-11-26): the frame the glass keeps, then the board's power-off, from a
// timer and not this click (power_leave).
void Home::OnPower(lv_event_t *)
{
    store::Flush();  // a setting changed within the last second is kept (STICKY_AGENT_DECK §11)
    power_leave::LeaveSoon(power_leave::How::kPowerOff, BuildOffFrame);
}

void Home::OnSound(lv_event_t *e)
{
    const Home *home = static_cast<Home *>(lv_event_get_user_data(e));
    model::SetSoundOn(lv_obj_has_state(home->sound_, LV_STATE_CHECKED));
}

// --- What the model says -----------------------------------------------------------------------------------------------------------

void Home::OnModel(const model::Change &change, void *user)
{
    static_cast<Home *>(user)->Heard(change);
}

// A record, as the page on view takes it. The moves that answer an event — a skip for an agent that joined, a celebrate for a session done, a
// dust for a sub-agent done, a spin at half the allowance — play where the person is looking: the overview or the agent's own page.
void Home::Heard(const model::Change &change)
{
    if (!carousel_ || !active_) {
        return;
    }
    switch (change.event) {
    case model::Event::kAgent: {
        const Agent *agent = model::FindAgent(static_cast<uint16_t>(change.id));
        if (agent != nullptr && current_id_ == 0 && change.added && model::AgentCount() > 1) {
            reaction_ = MascotMove::kSkip;
            has_reaction_ = true;
        } else if (agent != nullptr && current_id_ == 0 && agent->parent == 0 && change.was != AgentState::kDone &&
                   agent->state == AgentState::kDone && agent->limit == model::Limit::kNone) {
            reaction_ = MascotMove::kCelebrate;
            has_reaction_ = true;
        } else if (agent != nullptr && agent->parent != 0 && agent->parent == current_id_ && change.was != AgentState::kDone &&
                   agent->state == AgentState::kDone) {
            reaction_ = MascotMove::kDust;
            has_reaction_ = true;
        }
        break;
    }
    case model::Event::kUsage: {
        const int five = model::UsageKnown() ? model::GetUsage().five_hour_pct : -1;
        if (current_id_ == 0 && last_five_ >= 0 && last_five_ < 50 && five >= 50 && model::GetUsage().limit == model::Limit::kNone) {
            reaction_ = MascotMove::kSpin;
            has_reaction_ = true;
        }
        last_five_ = five;
        break;
    }
    case model::Event::kSound:
        stage_.SetHeard(model::SoundOn() && !standby_);
        lv_obj_set_state(sound_, LV_STATE_CHECKED, model::SoundOn());
        return;
    case model::Event::kStandby:
        // The page changes in place: a deck put on standby or made active starts its mascot's move over; a Connect or its timeout only
        // changes the chip, the line and the button, and rings Connect again as it comes back.
        {
            const bool now = model::Standby() != model::StandbyPage::kNone;
            if (now != standby_) {
                control_key_ = 0;  // put on standby or made active: Connect, or the overview's control, rings as it appears
            }
            Refresh(now != standby_);
        }
        return;
    case model::Event::kSettings:
    case model::Event::kBattery:
    case model::Event::kWifi:
        return;  // the settings' and the Wi-Fi page's, not the carousel's
    default:
        break;
    }
    Refresh(false);
}

// Every DESIGN `motion.self-update`: the state's time counts on, and the clock follows the minute.
void Home::OnTick(lv_timer_t *t)
{
    Home *home = static_cast<Home *>(lv_timer_get_user_data(t));
    const Agent *agent = home->CurrentAgent();
    if (agent != nullptr && home->chip_label_ != nullptr) {
        const uint32_t seconds = agent->since_s + (model::NowMs() - model::AgentReceivedMs(agent->id)) / 1000;
        char state[40];
        rules::FormatState(state, sizeof state, agent->state, agent->limit != model::Limit::kNone && agent->state == AgentState::kDone,
                           seconds);
        if (std::strcmp(lv_label_get_text(home->chip_label_), state) != 0) {
            lv_label_set_text(home->chip_label_, state);
        }
    }
    model::StandbyTick();  // Connect that ran out of time: the page says the Mac did not answer
    home->clock_.Update();
}

// --- The lifecycle -----------------------------------------------------------------------------------------------------------------

void Home::Enter()
{
    active_ = true;
    covered_ = false;
    if (!carousel_) {
        // The startup screen, for what is left of its hold; its mascot waves. Its first frame is a full refresh, which holds the glass
        // about 1.6 s on a V1.0: the hello and the hold begin once that frame is drawn, so the whole hello reaches the glass.
        stage_.Start();
        stage_.SetHeard(model::SoundOn());
        if (splash_drawn_) {
            BeginWave();
        } else {
            lv_display_add_event_cb(lv_obj_get_display(root_), OnSplashDrawn, LV_EVENT_REFR_READY, nullptr);
        }
        return;
    }
    Activate();
}

void Home::Exit()
{
    active_ = false;
    if (hold_ != nullptr) {
        // What is left of the hold, kept for the next time the startup screen is on top.
        const uint32_t spent = lv_tick_diff(lv_tick_get(), hold_began_);
        hold_left_ms_ = spent >= hold_left_ms_ ? 1 : hold_left_ms_ - spent;
        lv_timer_delete(hold_);
        hold_ = nullptr;
    }
    if (tick_ != nullptr) {
        lv_timer_delete(tick_);
        tick_ = nullptr;
    }
    if (subscription_ != 0) {
        model::Unsubscribe(subscription_);
        subscription_ = 0;
    }
    stage_.Stop();
}

void Home::Covered(bool covered)
{
    covered_ = covered;
    if (covered) {
        stage_.Stop();
    } else {
        stage_.Start();
        control_key_ = 0;  // uncovered: a control rings as it appears
        Refresh(false);
    }
}

Probe Home::Look() const
{
    Probe p;
    p.carousel = carousel_;
    p.page = current_;
    p.pages = carousel_ ? Pages() : 0;
    p.page_object = page_;
    p.stop = stop_;
    p.chip = chip_;
    p.review = review_;
    p.dots_stop = dots_stop_;
    p.wifi = wifi_;
    p.sound = sound_;
    p.settings = settings_;
    p.power = power_;
    p.link = link_;
    p.sleep = sleep_;
    p.dots = dots_;
    p.clock = clock_.Label();
    p.mascot = stage_.Built() ? stage_.Rig().root : nullptr;
    return p;
}

}  // namespace

void Create(lv_obj_t *root, lv_group_t *group)
{
    s_home.~Home();
    new (&s_home) Home();
    s_home.Create(root, group);
}
void Enter() { s_home.Enter(); }
void Exit() { s_home.Exit(); }
void Covered(bool covered) { s_home.Covered(covered); }
Probe Look() { return s_home.Look(); }
void HandOver() { s_home.HandOver(); }
void Rest(bool on) { s_home.Rest(on); }
bool OnView() { return s_home.OnView(); }

}  // namespace agent_deck::home
