// The glass's rules that need no hardware: the codes a grey fill is drawn with, which pixel of the one-bit frame each
// draws white, and how long a full refresh waits after the last one. Pure and constexpr, so tests/host checks them on
// the computer with no board (STICKY_DESIGN_TOKENS §4, §5).

#pragma once

#include <cstdint>
#include <initializer_list>

namespace lvgl_display {

// A grey fill's code in LVGL's L8 frame: one step above the plain grey, so the one-bit frame draws it as a dither —
// a black-and-white pattern locked to the glass's pixels, shifted at each full refresh — that every partial refresh keeps, while a grey text
// or line of the plain level still thresholds to solid black or white. A greyscale refresh reads both as the grey
// (DESIGN → Colors → The four levels; STICKY_DESIGN_TOKENS §4).
inline constexpr uint8_t kDitherDark = 0x56;   // #555555's fill: one pixel in four white
inline constexpr uint8_t kDitherLight = 0xAB;  // #AAAAAA's fill: three pixels in four white

// The two sparse dithers a disabled control's words are drawn in, lighter than the light dither: one black pixel in
// sixteen on the control's face, one in eight on the white page (DESIGN → Components → States → Disabled). They are no
// panel level — a greyscale refresh reads them, like any code, by its top two bits, as white. Their codes sit mid-range
// in that band, away from white and from the plain greys, so a rounded edge's blend rarely lands on one.
inline constexpr uint8_t kDitherSixteenth = 0xC1;  // one pixel in sixteen black: a disabled control's words on its face
inline constexpr uint8_t kDitherEighth = 0xC2;     // one pixel in eight black: a disabled row's name on the page

// THE MASCOT'S FADES (DESIGN → Colors → The mascot's greys; STICKY_DESIGN_TOKENS §4.1; the person, 2026-11-28): lit from above, each of
// its body and its turned-away side a fade from the mascot's top row to its feet, white counts of 64 through the Bayer below. The
// glass finds a mascot's top and feet in the frame (lvgl_display::AddFade), so the fade squashes, stretches and crouches with it.
// Each code reads as its old flat grey where no fade is known — a greyscale refresh by its top two bits, the one-bit frame by
// `flat` — and is a value no other fill, text or line draws: each is off the plain greys and the other codes, and anti-aliasing is
// off, so no blended edge lands on one.
inline constexpr uint8_t kDitherFadeBody = 0x57;        // the body, hands and legs
inline constexpr uint8_t kDitherFadeShade = 0x02;       // a side turned away
inline constexpr uint8_t kDitherFadeFadedBody = 0xAC;   // a previous chat's body
inline constexpr uint8_t kDitherFadeFadedShade = 0x58;  // its turned-away side
struct FadeEnds {
    uint8_t code;
    uint8_t top;   // white pixels of 64 at the mascot's top row
    uint8_t feet;  // at its feet
    uint8_t flat;  // with no fade known: the old flat grey
};
inline constexpr FadeEnds kFades[] = {
    {kDitherFadeBody, 29, 0, 16},        // 45 % white to black; flat, the dark dither
    {kDitherFadeShade, 13, 0, 0},        // 20 % to black; flat, black
    {kDitherFadeFadedBody, 45, 26, 48},  // 70 % to 40 %; flat, the light dither
    {kDitherFadeFadedShade, 38, 13, 16}, // 60 % to 20 %; flat, the dark dither
};

// The levels of the token header past the panel's four: the two sparse dithers, then the mascot's four fades — fills only.
inline constexpr uint8_t kLevelSparseSixteenth = 4;
inline constexpr uint8_t kLevelSparseEighth = 5;
inline constexpr uint8_t kLevelFadeBody = 6;
inline constexpr uint8_t kLevelFadeShade = 7;
inline constexpr uint8_t kLevelFadeFadedBody = 8;
inline constexpr uint8_t kLevelFadeFadedShade = 9;

// The L8 code a fill of `level` (0 black … 3 white, then the sparse dithers and the fades) is drawn with: levels 1 and 2 as their
// dithers.
constexpr uint8_t FillCode(uint8_t level)
{
    return level == 1                       ? kDitherDark
           : level == 2                     ? kDitherLight
           : level == kLevelSparseSixteenth ? kDitherSixteenth
           : level == kLevelSparseEighth    ? kDitherEighth
           : level == kLevelFadeBody        ? kDitherFadeBody
           : level == kLevelFadeShade       ? kDitherFadeShade
           : level == kLevelFadeFadedBody   ? kDitherFadeFadedBody
           : level == kLevelFadeFadedShade  ? kDitherFadeFadedShade
           : level > 3                      ? uint8_t{0xFF}
                                            : static_cast<uint8_t>(level * 0x55);
}

// THE ONE DITHER (the person, 2026-11-28: "our 4 grey patterns should follow this dither as well"): every grey is the 8 x 8 Bayer
// matrix at its count of white pixels in 64 — a pixel is white where its threshold is under the count. So the patterns nest: each
// lighter grey's black pixels are among the darker one's, and words in a sparse dither are the face with its dots taken out. At 16
// and 48 the matrix is a two-by-two lattice, at 60 a four-by-four one; at 56 its black pixels stagger.
inline constexpr uint8_t kBayer8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38},
    {60, 28, 52, 20, 62, 30, 54, 22}, {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37},  {63, 31, 55, 23, 61, 29, 53, 21},
};
constexpr bool BayerWhite(int count, int column, int row)
{
    return kBayer8[row & 7][column & 7] < count;
}

// A dither code's white pixels of 64 — a fade's flat count — or -1 for any other value, which thresholds at the middle.
constexpr int WhiteCount(uint8_t value)
{
    switch (value) {
    case kDitherDark: return 16;
    case kDitherLight: return 48;
    case kDitherEighth: return 56;
    case kDitherSixteenth: return 60;
    default: break;
    }
    for (const FadeEnds &f : kFades) {
        if (f.code == value) {
            return f.flat;
        }
    }
    return -1;
}

constexpr bool IsFade(uint8_t value)
{
    for (const FadeEnds &f : kFades) {
        if (f.code == value) {
            return true;
        }
    }
    return false;
}

// A fade code's white pixels of 64 at screen row `row` of a mascot whose top row is `top` and whose feet are on `bottom`: straight from
// its top's count to its feet's, held at either end. Any other value: its WhiteCount.
constexpr int FadeCount(uint8_t value, int row, int top, int bottom)
{
    for (const FadeEnds &f : kFades) {
        if (f.code != value) {
            continue;
        }
        if (bottom <= top || row <= top) {
            return f.top;
        }
        if (row >= bottom) {
            return f.feet;
        }
        return f.top + (static_cast<int>(f.feet) - f.top) * (row - top) / (bottom - top);
    }
    return WhiteCount(value);
}

// Whether row `y` of an L8 frame `width` pixels wide holds a fade code.
inline bool RowHoldsFade(const uint8_t *frame, int width, int y)
{
    const uint8_t *row = frame + static_cast<long>(y) * width;
    for (int x = 0; x < width; ++x) {
        if (IsFade(row[x])) {
            return true;
        }
    }
    return false;
}
// A mascot's top row and its feet in an L8 frame `width` x `height`: the unbroken run of rows holding a fade code that lies nearest
// the middle of its box's rows `y1`–`y2`, looked for as far as a box's height past either edge — so a jump above the box is found,
// and a neighbour's mascot in the next row, past a row with none, is not. None: `bottom` under `top`.
inline void FindFadeRun(const uint8_t *frame, int width, int height, int y1, int y2, int *top, int *bottom)
{
    *top = 0;
    *bottom = -1;
    const int reach = y2 - y1 + 1;
    const int middle = (y1 + y2) / 2;
    int seed = -1;
    for (int d = 0; d <= reach / 2 + reach && seed < 0; ++d) {
        for (const int y : {middle - d, middle + d}) {
            if (y >= 0 && y < height && RowHoldsFade(frame, width, y)) {
                seed = y;
                break;
            }
        }
    }
    if (seed < 0) {
        return;
    }
    int t = seed, b = seed;
    while (t > 0 && RowHoldsFade(frame, width, t - 1)) {
        --t;
    }
    while (b + 1 < height && RowHoldsFade(frame, width, b + 1)) {
        ++b;
    }
    *top = t;
    *bottom = b;
}

// Whether an L8 pixel draws white in the one-bit frame, given its column and row on the panel (the frame's own pixel,
// so a pattern never moves with what is drawn over it): a dither code by the Bayer at its count, anything else by a threshold at
// the middle.
constexpr bool OneBitWhite(uint8_t value, int column, int row)
{
    const int count = WhiteCount(value);
    return count >= 0 ? BayerWhite(count, column, row) : value >= 128;
}

// THE DITHER'S PHASE (STICKY_DESIGN_TOKENS §4; the person, 2026-11-27): every pattern above shifted by the same offset, which steps
// at each full refresh — when the whole frame is drawn again, so no fill shows a seam — so a dither's lone pixels are never always the
// same ones. Hours of one move over a dithered fill left a print of it in the glass (STICKY_EPAPER_WAVEFORMS §6). The four phases put
// the dark dither's white pixel, and the light dither's black one, on each corner of its two-by-two lattice in turn, and shift
// every other count with them.
inline constexpr int kDitherPhases = 4;
constexpr int NextDitherPhase(int phase)
{
    return (phase + 1) % kDitherPhases;
}
constexpr bool OneBitWhite(uint8_t value, int column, int row, int phase)
{
    return OneBitWhite(value, column + phase, row + (phase >> 1));
}

// THE GLASS INVERTED (DESIGN → Colors → Inverted; STICKY_DESIGN_TOKENS §2.4): every pixel the other way, but for two codes. The light
// dither draws as the eighth's pattern flipped — one white pixel in eight, not the dark dither's one in four — so white words on a card
// read 6 : 1 where a plain flip would leave 3.5 : 1. A disabled control's words on its face draw light grey, the dark dither flipped —
// three white pixels in four; flipped plainly, one in sixteen, and at one in four they sank into the face (the person, 2026-11-27).
constexpr uint8_t InvertedCode(uint8_t value)
{
    return value == kDitherLight ? kDitherEighth : value == kDitherSixteenth ? kDitherDark : value;
}
constexpr bool OneBitWhite(uint8_t value, int column, int row, int phase, bool inverted)
{
    return inverted ? !OneBitWhite(InvertedCode(value), column, row, phase) : OneBitWhite(value, column, row, phase);
}
// A fade's pixel at its count (FadeCount), shifted by the phase and flipped when the glass is inverted, as every dither is. `dot` is the
// glass pixels a side of one of its dither's dots spans: the mascot's dots grow with it, so its texture is the same at every size.
constexpr bool FadeWhite(int count, int column, int row, int phase, bool inverted, int dot = 1)
{
    const bool white = BayerWhite(count, column / dot + phase, row / dot + (phase >> 1));
    return inverted ? !white : white;
}
// A greyscale refresh's level, 0 black to 3 white, inverted: the two true greys trade places.
constexpr uint8_t GrayLevel(uint8_t level, bool inverted)
{
    return inverted ? static_cast<uint8_t>(3 - level) : level;
}

// Which partial refreshes count toward the limit that forces a full one (DESIGN → Motion; STICKY_DESIGN_TOKENS §5): every one,
// or — while the keyboard is open — only the frames a typing press caused, so the ring moving between keys and rows draws
// partials that do not count — up to the ceiling below.
enum class PartialCounting : uint8_t { kEvery, kTypingOnly };

// How many partials a frame that took `needed` adds to the count: all of them, or none when only typing counts and the frame
// is not a typing press's.
constexpr uint32_t PartialsCounted(PartialCounting counting, bool typed, uint32_t needed)
{
    return counting == PartialCounting::kTypingOnly && !typed ? 0 : needed;
}

// Whether a frame that counts `counted` partials is drawn full, because they would take the count since the last full
// refresh past `limit`. A frame that counts none is never forced full.
constexpr bool PartialsOverLimit(uint32_t partials, uint32_t counted, uint32_t limit)
{
    return counted != 0 && partials + counted > limit;
}

// The ceiling on the partials that do not count: while only typing counts, a ring move and a page switch's frame add to a second
// count, and the frame that would take it past this many is drawn full, so the dither and the rings of a long walk never build up
// unseen. A page switch (Shift, 123, ABC, #+=) is not among them: it counts as one partial, like a typing press. The 60 is a start,
// to be tuned on the glass (STICKY_DESIGN_TOKENS §5).
inline constexpr uint32_t kUncountedPartialLimit = 60;

// How long a full or grey refresh waits so two never run back to back: the rest of the last one's own time since it
// ended, or nothing when none has run (STICKY_DESIGN_TOKENS §5).
constexpr uint32_t FlashWaitMs(bool flashed_before, int64_t since_ms, uint32_t flash_ms)
{
    if (!flashed_before || since_ms >= static_cast<int64_t>(flash_ms)) {
        return 0;
    }
    return since_ms <= 0 ? flash_ms : flash_ms - static_cast<uint32_t>(since_ms);
}

}  // namespace lvgl_display
