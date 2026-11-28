#include "widgets/network_row.h"

#include "design_tokens.h"
#include "internal/base.h"
#include "internal/marks.h"
#include "widgets/list_row.h"

namespace widgets {
namespace dt = design_tokens;

namespace {
// The card look is the row's own, kept on the row itself so a later SetNetworkRow draws it again.
constexpr lv_obj_flag_t kCardLook = LV_OBJ_FLAG_USER_3;

constexpr int32_t kSignalGlyphWidth = 40;
constexpr int32_t kSignalGlyphHeight = 30;
// The name's and the facts' room: the row's 400 inside its padding, less the signal glyph, which stands alone, and a gap: 344 px,
// 28 characters of `caption` at 12 px a character — where a longer name stops at the dots or steps along (NetworkName).
constexpr int32_t kWords = dt::kSpacingContent - 2 * dt::kSpacingMd - kSignalGlyphWidth - dt::kSpacingMd;

lv_obj_t *Mark(lv_obj_t *parent, const lv_image_dsc_t *glyph, lv_color_t colour)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, glyph);
    lv_obj_set_style_image_recolor(image, colour, 0);
    lv_obj_set_style_image_recolor_opa(image, LV_OPA_COVER, 0);
    lv_obj_remove_flag(image, LV_OBJ_FLAG_CLICKABLE);
    return image;
}

// A `caption` fact — the deck's semibold, never the regular weight, which read as another pixel font (the person, 2026-11-28) — `text-secondary` at rest, `text-on-fill` on the inverted row and `text-primary` on the card. Its
// colour is its own: the row's states do not reach a label that has one.
lv_obj_t *Word(lv_obj_t *parent, const char *text, bool inverted, bool card)
{
    lv_obj_t *word = detail::Line(parent, ui::Type::kCaption, text, !inverted && !card);
    if (inverted) {
        lv_obj_set_style_text_color(word, ui::Level(dt::kColorTextOnFill), 0);
    }
    return word;
}

// One fact: an optional glyph, then its word, `spacing.sm` apart. A second fact stands `spacing.lg` after the first one's word
// (the draft's 8 px gap between facts, with the 8 px either side of it).
void Fact(lv_obj_t *facts, const lv_image_dsc_t *glyph, const char *text, bool inverted, bool card, bool second = false)
{
    lv_obj_t *first = nullptr;
    if (glyph != nullptr) {
        first = Mark(facts, glyph, ui::Level(inverted ? dt::kColorTextOnFill : dt::kColorTextPrimary));
    }
    lv_obj_t *word = Word(facts, text, inverted, card);
    if (second) {
        lv_obj_set_style_margin_left(first != nullptr ? first : word, dt::kSpacingMd, 0);
    }
}

const lv_image_dsc_t *SignalLit(int signal)
{
    return signal >= 3 ? &widgets_mark_glyph_signal_strong
           : signal == 2 ? &widgets_mark_glyph_signal_fair
           : signal == 1 ? &widgets_mark_glyph_signal_weak
                         : nullptr;
}

// The signal glyph, alone, at the row's right end whatever the name's length and centred on the row's height: no word under it (DESIGN →
// Exceptions → The signal glyph without a word). The unlit bars are the strongest glyph in the light dither on the white row, and the
// dark dither on the card, whose ground is the light one, and on the black row (as faint, mirrored); the lit bars over them on the same
// canvas, black (white on black); the count of lit bars and the faint rest are the reading.
void SignalGlyph(lv_obj_t *row, int signal, bool inverted, bool card)
{
    lv_obj_t *canvas = detail::Bare(row);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(canvas, kSignalGlyphWidth, kSignalGlyphHeight);
    lv_obj_align(canvas, LV_ALIGN_RIGHT_MID, 0, 0);
    if (signal < 3) {
        lv_obj_t *unlit = Mark(canvas, &widgets_mark_glyph_signal_strong,
                               inverted || card ? ui::Fill(dt::kColorScalePrimary1) : ui::Fill(dt::kColorBand));
        lv_obj_set_pos(unlit, 0, 0);
    }
    if (const lv_image_dsc_t *lit = SignalLit(signal)) {
        lv_obj_t *bars = Mark(canvas, lit, ui::Level(inverted ? dt::kColorTextOnFill : dt::kColorTextPrimary));
        lv_obj_set_pos(bars, 0, 0);
    }
}

// The card look: the row on the light dither under black words, as the question's cards, its words `spacing.md` and `spacing.sm` inside
// and no edge (the person, 2026-11-26: "light grey background not outline"). Off, the row takes the list row's own white.
void CardLook(lv_obj_t *row, bool on)
{
    if (on) {
        lv_obj_set_style_bg_color(row, ui::Fill(dt::kColorBand), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    } else {
        lv_obj_remove_local_style_prop(row, LV_STYLE_BG_COLOR, 0);
        lv_obj_remove_local_style_prop(row, LV_STYLE_BG_OPA, 0);
    }
}

// Everything under the name: the facts line and the signal glyph, drawn for the state.
void Fill(lv_obj_t *row, bool locked, int signal, NetworkState state)
{
    const bool chosen = state != NetworkState::kRest;
    const bool card = chosen && lv_obj_has_flag(row, kCardLook);
    const bool inverted = chosen && !card;
    // The name is the row's first child, kept; the rest is made again.
    while (lv_obj_get_child_count(row) > 1) {
        lv_obj_delete(lv_obj_get_child(row, 1));
    }
    SetListRowChosen(row, inverted);
    // The card look is the row on the light dither with every word black; the inversion and the rest take the row's styles. Only a row with
    // the card look is drawn by it, so a face a screen gave another row stays.
    if (lv_obj_has_flag(row, kCardLook)) {
        CardLook(row, card);
    }

    lv_obj_t *facts = detail::Bare(row);
    lv_obj_set_size(facts, kWords, ui::LineBox(ui::Type::kCaption));
    lv_obj_set_flex_flow(facts, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(facts, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(facts, dt::kSpacingSm, 0);
    switch (state) {
    case NetworkState::kConnected:
        Fact(facts, &widgets_mark_glyph_fact_check, "Connected", inverted, card);
        if (locked) {
            Fact(facts, &widgets_mark_glyph_lock, "Locked", inverted, card, true);
        } else {
            Fact(facts, nullptr, "Open", inverted, card, true);
        }
        break;
    case NetworkState::kConnecting:
        Fact(facts, nullptr, "Connecting…", inverted, card);
        break;
    case NetworkState::kRest:
        if (locked) {
            Fact(facts, &widgets_mark_glyph_lock, "Locked", inverted, card);
        } else {
            Fact(facts, nullptr, "Open", inverted, card);
        }
        break;
    }
    // A row a screen stood on a card's face at rest (the agent deck's list) takes the card's unlit bars too, as the card look does.
    const bool on_card = lv_obj_get_style_bg_opa(row, LV_PART_MAIN) == LV_OPA_COVER &&
                         lv_color_eq(lv_obj_get_style_bg_color(row, LV_PART_MAIN), ui::Fill(dt::kColorBand));
    SignalGlyph(row, signal, inverted, card || (!inverted && on_card));
}
}  // namespace

lv_obj_t *MakeNetworkRow(lv_obj_t *parent, const char *name, bool locked, int signal, NetworkState state, NetworkLook look,
                         NetworkName name_fit, uint32_t key)
{
    // The home row's shell: 80 px, `rounded.lg`, its ring outside, the chosen inversion. The name is `caption-strong` over its facts in
    // `caption`; a stepped name is a stepped line in the same role, which takes its colour from the row as the dotted label does.
    const bool stepped = name_fit == NetworkName::kStepped;
    lv_obj_t *row = MakeListRow(parent, name, nullptr, nullptr, nullptr, stepped ? ui::Type::kCaptionStrong : ui::Type::kLabel,
                                stepped ? ListRowFit::kStepped : ListRowFit::kDots, key);
    lv_obj_t *title = lv_obj_get_child(row, 0);
    if (!stepped) {
        lv_obj_set_style_text_font(title, ui::Font(ui::Type::kCaptionStrong), 0);
        ui::FitLineBox(title, ui::Type::kCaptionStrong);
    }
    lv_obj_set_width(title, kWords);
    if (look == NetworkLook::kCard) {
        lv_obj_add_flag(row, kCardLook);
    }
    Fill(row, locked, signal, state);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    detail::JoinGroup(row);
    return row;
}

void SetNetworkRow(lv_obj_t *row, bool locked, int signal, NetworkState state)
{
    Fill(row, locked, signal, state);
}

}  // namespace widgets
