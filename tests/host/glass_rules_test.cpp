// Host tests of the glass's rules (components/lvgl_display/include/glass_rules.h): the dither patterns, the fill
// codes and the back-to-back wait, run on the computer with no board (STICKY_DESIGN_TOKENS §4, §5). A dither is
// checked over a whole 4 x 4 cell of the panel's pixels, the period of the sparsest pattern.
// Build and run: bash tests/host/run.sh

#include <cstdio>
#include <initializer_list>

#include "glass_rules.h"

using namespace lvgl_display;

namespace {

int s_failures = 0;
int s_checks = 0;

void Check(bool ok, const char *what)
{
    ++s_checks;
    if (!ok) {
        ++s_failures;
        std::printf("FAIL  %s\n", what);
    }
}

// How many of a 4 x 4 cell's sixteen pixels draw white for one L8 value.
int WhiteInCell(uint8_t value)
{
    int white = 0;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            white += OneBitWhite(value, column, row) ? 1 : 0;
        }
    }
    return white;
}

void TestDither()
{
    Check(WhiteInCell(kDitherDark) == 4, "the dark dither draws one pixel in four white");
    Check(OneBitWhite(kDitherDark, 0, 0) && OneBitWhite(kDitherDark, 2, 2) && !OneBitWhite(kDitherDark, 1, 1),
          "the dark dither's white pixel is the Bayer's: even column, even row");
    Check(WhiteInCell(kDitherLight) == 12, "the light dither draws three pixels in four white");
    Check(!OneBitWhite(kDitherLight, 0, 1) && !OneBitWhite(kDitherLight, 2, 3) && OneBitWhite(kDitherLight, 0, 0),
          "the light dither's black pixel is the Bayer's: even column, odd row");
    Check(kDitherDark == 0x55 + 1 && kDitherLight == 0xAA + 1, "each dither code is one step above its plain grey");
}

// The two sparse dithers of a disabled control's words: one black pixel in eight on the page, in sixteen on a face.
void TestSparseDither()
{
    Check(WhiteInCell(kDitherEighth) == 14, "the eighth dither draws seven pixels in eight white");
    Check(WhiteInCell(kDitherSixteenth) == 15, "the sixteenth dither draws fifteen pixels in sixteen white");
    Check(!OneBitWhite(kDitherEighth, 2, 1) && !OneBitWhite(kDitherEighth, 0, 3) && OneBitWhite(kDitherEighth, 0, 1) &&
              OneBitWhite(kDitherEighth, 2, 3),
          "the eighth dither's black pixels stagger, the Bayer's at 56");
    Check(!OneBitWhite(kDitherSixteenth, 0, 3) && !OneBitWhite(kDitherSixteenth, 4, 7) && OneBitWhite(kDitherSixteenth, 2, 1) &&
              OneBitWhite(kDitherSixteenth, 0, 1),
          "the sixteenth dither's black pixel is at every fourth column and row");
    // Every black pixel of a sparse pattern is one of the light dither's: words in it are the face with dots taken out, never
    // a dot where the face has none.
    bool subset = true;
    for (int row = 0; row < 8; ++row) {
        for (int column = 0; column < 8; ++column) {
            for (uint8_t sparse : {kDitherEighth, kDitherSixteenth}) {
                if (!OneBitWhite(sparse, column, row) && OneBitWhite(kDitherLight, column, row)) {
                    subset = false;
                }
            }
        }
    }
    Check(subset, "every sparse black pixel is also a light-dither black pixel");
    Check(WhiteInCell(kDitherSixteenth) > WhiteInCell(kDitherEighth) && WhiteInCell(kDitherEighth) > WhiteInCell(kDitherLight),
          "the patterns run lighter: dark, light, eighth, sixteenth");
    Check(kDitherEighth >= 0xC0 && kDitherSixteenth >= 0xC0, "a greyscale refresh reads both as white (top two bits 3)");
    Check(kDitherEighth != kDitherSixteenth && kDitherEighth != 0xFF && kDitherSixteenth != 0xFF,
          "each code is its own, and neither is white");
}

// The glass inverted: every pixel the other way at every phase, but the light dither, which draws as one white pixel in eight —
// a card's white words 6 : 1, where the dark dither's one in four would leave 3.5 : 1 (DESIGN → Colors → Inverted).
int WhiteInCellInverted(uint8_t value, int phase)
{
    int white = 0;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            white += OneBitWhite(value, column, row, phase, true) ? 1 : 0;
        }
    }
    return white;
}

void TestInverted()
{
    bool flipped = true;
    for (int phase = 0; phase < kDitherPhases; ++phase) {
        for (const uint8_t value : {uint8_t{0x00}, uint8_t{0x55}, kDitherDark, uint8_t{0xAA}, kDitherEighth, uint8_t{0xFF}}) {
            for (int row = 0; row < 4; ++row) {
                for (int column = 0; column < 4; ++column) {
                    flipped = flipped && OneBitWhite(value, column, row, phase, true) == !OneBitWhite(value, column, row, phase);
                }
            }
        }
        Check(WhiteInCellInverted(kDitherLight, phase) == 2, "inverted, the light dither draws one pixel in eight white, at every phase");
        Check(WhiteInCellInverted(kDitherSixteenth, phase) == 12,
              "inverted, a disabled control's words on its face draw light grey, three pixels in four white, at every phase");
    }
    Check(flipped, "inverted, every other code draws each pixel the other way, at every phase");
    Check(WhiteInCellInverted(0x00, 0) == 16 && WhiteInCellInverted(0xFF, 0) == 0, "black draws white and white black");
    Check(WhiteInCellInverted(kDitherDark, 0) == 12, "the dark dither draws three in four white: quiet words light on the black");
    Check(WhiteInCellInverted(kDitherLight, 0) < WhiteInCellInverted(kDitherDark, 0),
          "a card stays darker than the quiet words, so white words on it keep their floor");
    bool flipped_after = true;
    for (int phase = 0; phase < kDitherPhases; ++phase) {
        for (int row = 0; row < 4; ++row) {
            for (int column = 0; column < 4; ++column) {
                flipped_after = flipped_after && OneBitWhite(kDitherLight, column, row, phase, false) == OneBitWhite(kDitherLight, column, row, phase);
            }
        }
    }
    Check(flipped_after, "not inverted, every code draws as it always has");
    Check(WhiteInCellInverted(kDitherSixteenth, 0) > WhiteInCellInverted(kDitherLight, 0) && WhiteInCellInverted(kDitherSixteenth, 0) < 16,
          "a disabled control's words stand light grey on their dark face: they read, and are not the white of a live word");
    Check(InvertedCode(kDitherLight) == kDitherEighth && InvertedCode(kDitherSixteenth) == kDitherDark && InvertedCode(kDitherDark) == kDitherDark &&
              InvertedCode(kDitherEighth) == kDitherEighth && InvertedCode(0xFF) == 0xFF,
          "only the light dither and the disabled face's words take another pattern");
    Check(GrayLevel(0, true) == 3 && GrayLevel(1, true) == 2 && GrayLevel(2, true) == 1 && GrayLevel(3, true) == 0 && GrayLevel(1, false) == 1,
          "a greyscale refresh trades black for white and the two greys for each other");
}

void TestThreshold()
{
    Check(WhiteInCell(0x00) == 0, "black draws black");
    Check(WhiteInCell(0x55) == 0, "plain dark grey, a text or line, thresholds to black");
    Check(WhiteInCell(0xAA) == 16, "plain light grey, a text or line, thresholds to white");
    Check(WhiteInCell(0xFF) == 16, "white draws white");
    Check(WhiteInCell(0xC0) == 16 && WhiteInCell(0xC3) == 16, "the codes beside the sparse ones threshold to white");
    Check(!OneBitWhite(127, 0, 0) && OneBitWhite(128, 0, 0), "the threshold sits at 128");

    // The phase: each step a new corner of the two-by-two block for the dark dither's white pixel and the light dither's black one,
    // so over the four phases every pixel of a dark fill is white once and every pixel of a light fill black once.
    Check(NextDitherPhase(kDitherPhases - 1) == 0, "the phase comes back round after four");
    for (int column = 0; column < 8; ++column) {
        for (int row = 0; row < 8; ++row) {
            int dark_white = 0, light_black = 0;
            for (int phase = 0; phase < kDitherPhases; ++phase) {
                dark_white += OneBitWhite(kDitherDark, column, row, phase) ? 1 : 0;
                light_black += OneBitWhite(kDitherLight, column, row, phase) ? 0 : 1;
            }
            Check(dark_white == 1 && light_black == 1, "over four phases each pixel takes the dark dither's white and the light one's black once");
        }
    }
    Check(OneBitWhite(kDitherDark, 1, 1, 0) == OneBitWhite(kDitherDark, 1, 1), "phase 0 is the pattern itself");
    for (int phase = 0; phase < kDitherPhases; ++phase) {
        for (const uint8_t sparse : {kDitherEighth, kDitherSixteenth}) {
            bool inside = true;
            for (int column = 0; column < 8; ++column) {
                for (int row = 0; row < 8; ++row) {
                    inside = inside && (OneBitWhite(sparse, column, row, phase) || !OneBitWhite(kDitherLight, column, row, phase));
                }
            }
            Check(inside, "in every phase each sparse pattern's black pixels are among the light dither's");
        }
        Check(OneBitWhite(255, 3, 5, phase) && !OneBitWhite(0, 3, 5, phase), "black and white are not shifted");
    }
}

void TestFillCode()
{
    Check(FillCode(0) == 0x00, "a level 0 fill is black");
    Check(FillCode(1) == kDitherDark, "a level 1 fill is the dark dither");
    Check(FillCode(2) == kDitherLight, "a level 2 fill is the light dither");
    Check(FillCode(3) == 0xFF, "a level 3 fill is white");
    Check(FillCode(kLevelSparseSixteenth) == kDitherSixteenth, "level 4 is the sixteenth dither");
    Check(FillCode(kLevelSparseEighth) == kDitherEighth, "level 5 is the eighth dither");
    Check(FillCode(10) == 0xFF, "a level past the sparse two and the four fades is white");
}

void TestFlashWait()
{
    Check(FlashWaitMs(false, 0, 1600) == 0, "nothing waits before the first full refresh");
    Check(FlashWaitMs(true, 0, 1600) == 1600, "a full asked for as the last ends waits its whole time");
    Check(FlashWaitMs(true, 400, 1000) == 600, "a full waits the rest of the last one's time");
    Check(FlashWaitMs(true, 1000, 1000) == 0, "a full asked for once the time has passed runs at once");
    Check(FlashWaitMs(true, 5000, 1000) == 0, "a full long after the last runs at once");
    Check(FlashWaitMs(true, -3, 1000) == 1000, "a clock read before the end never waits longer than the last took");
}

// A run of frames on the partial counter the way display.cpp's Send keeps it: `partials` since the last full refresh, each
// frame typed or not, `needed` 1 (a V2.0 frame) or 2 (a V1.0 page change). Returns how many were drawn full.
struct Counter {
    uint32_t partials = 0;
    uint32_t uncounted = 0;  // the ceiling's count: the frames that did not count
    uint32_t fulls = 0;
    PartialCounting counting = PartialCounting::kEvery;
    void Frame(bool typed, uint32_t needed = 1)
    {
        const uint32_t counted = PartialsCounted(counting, typed, needed);
        const uint32_t not_counted = needed - counted;
        if (PartialsOverLimit(partials, counted, 20) || PartialsOverLimit(uncounted, not_counted, kUncountedPartialLimit)) {
            ++fulls;
            partials = 0;
            uncounted = 0;
        } else {
            partials += counted;
            uncounted += not_counted;
        }
    }
};

void TestPartialCounting()
{
    Check(PartialsCounted(PartialCounting::kEvery, false, 1) == 1 && PartialsCounted(PartialCounting::kEvery, true, 2) == 2,
          "every frame counts what it needed by default, typed or not");
    Check(PartialsCounted(PartialCounting::kTypingOnly, true, 1) == 1 && PartialsCounted(PartialCounting::kTypingOnly, true, 2) == 2,
          "a typing press's frame counts all it needed while only typing counts");
    Check(PartialsCounted(PartialCounting::kTypingOnly, false, 1) == 0 && PartialsCounted(PartialCounting::kTypingOnly, false, 2) == 0,
          "a ring move or a page switch counts nothing while only typing counts");
    Check(!PartialsOverLimit(19, 1, 20) && !PartialsOverLimit(20, 0, 20), "the 20th counts, and a frame counting none is never full");
    Check(PartialsOverLimit(20, 1, 20) && PartialsOverLimit(19, 2, 20) && !PartialsOverLimit(18, 2, 20),
          "the 21st partial is drawn full, and a V1.0 page change that would pass the limit with its two");

    Counter every;  // the rule as it stood: 20 partials, then the next is full
    for (int i = 0; i < 21; ++i) {
        every.Frame(false);
    }
    Check(every.fulls == 1 && every.partials == 0, "with every frame counting, the 21st frame is the first full");

    Counter typing;
    typing.counting = PartialCounting::kTypingOnly;
    for (int i = 0; i < static_cast<int>(kUncountedPartialLimit); ++i) {
        typing.Frame(false);  // sixty ring moves, rows entered and left
    }
    Check(typing.fulls == 0 && typing.partials == 0, "ring moves in the keyboard do not count toward the twenty, nor force a full up to the ceiling");
    typing.Frame(false);
    Check(typing.fulls == 1 && typing.uncounted == 0, "the 61st uncounted partial is drawn full, and the full resets both counts");
    for (int i = 0; i < static_cast<int>(kUncountedPartialLimit); ++i) {
        typing.Frame(false);
    }
    typing.Frame(true);
    Check(typing.fulls == 1 && typing.partials == 1 && typing.uncounted == 60, "a typing press counts as one and adds nothing to the ceiling");
    typing = Counter{};  // fresh for the walk below
    typing.counting = PartialCounting::kTypingOnly;
    for (int i = 0; i < 20; ++i) {
        typing.Frame(true);
        typing.Frame(false);  // each typed character is followed by a ring move
    }
    Check(typing.fulls == 0 && typing.partials == 20, "twenty typed characters, with their ring moves, are the twenty");
    typing.Frame(false);
    Check(typing.fulls == 0, "a ring move after the twentieth character is still a partial");
    typing.Frame(true);
    Check(typing.fulls == 1 && typing.partials == 0, "the 21st typed character is drawn full");

    Counter pages;  // a page switch (Shift, 123, ABC, #+=) counts as one partial, a typing press's: the 21st is drawn full
    pages.counting = PartialCounting::kTypingOnly;
    for (int i = 0; i < 20; ++i) {
        pages.Frame(true);  // the keyboard says NoteTyping for it; a switch redraws on the same screen, so needs one
    }
    Check(pages.fulls == 0 && pages.partials == 20, "twenty page switches count twenty, and no ceiling count");
    pages.Frame(true);
    Check(pages.fulls == 1 && pages.partials == 0, "the 21st page switch is drawn full");
}

// THE ONE DITHER AND THE MASCOT'S FADES (STICKY_DESIGN_TOKENS §4.1): every count is the 8 x 8 Bayer, so the patterns nest; the
// fades run from their top's count to their feet's, the turned side darker at every row, and fall back to their flat greys.
int WhiteIn8(int count)
{
    int white = 0;
    for (int row = 0; row < 8; ++row) {
        for (int column = 0; column < 8; ++column) {
            white += BayerWhite(count, column, row) ? 1 : 0;
        }
    }
    return white;
}

void TestOneDither()
{
    bool exact = true, nested = true;
    for (int count = 0; count <= 64; ++count) {
        exact = exact && WhiteIn8(count) == count;
        for (int row = 0; row < 8 && count > 0; ++row) {
            for (int column = 0; column < 8; ++column) {
                nested = nested && (!BayerWhite(count - 1, column, row) || BayerWhite(count, column, row));
            }
        }
    }
    Check(exact, "the Bayer at count n draws n white pixels of 64");
    Check(nested, "each count's white pixels hold the one before's: the patterns nest");
    Check(WhiteCount(kDitherDark) == 16 && WhiteCount(kDitherLight) == 48 && WhiteCount(kDitherEighth) == 56 &&
              WhiteCount(kDitherSixteenth) == 60 && WhiteCount(0x00) < 0 && WhiteCount(0x55) < 0 && WhiteCount(0xFF) < 0,
          "the four greys are the Bayer at 16, 48, 56 and 60; a plain level thresholds");
}

void TestFades()
{
    Check(IsFade(kDitherFadeBody) && IsFade(kDitherFadeShade) && IsFade(kDitherFadeFadedBody) && IsFade(kDitherFadeFadedShade) &&
              !IsFade(kDitherDark) && !IsFade(0x00) && !IsFade(0xFF),
          "the four fade codes are their own");
    Check(FillCode(kLevelFadeBody) == kDitherFadeBody && FillCode(kLevelFadeShade) == kDitherFadeShade &&
              FillCode(kLevelFadeFadedBody) == kDitherFadeFadedBody && FillCode(kLevelFadeFadedShade) == kDitherFadeFadedShade,
          "levels 6 to 9 fill with the fade codes");
    Check((kDitherFadeBody >> 6) == 1 && (kDitherFadeShade >> 6) == 0 && (kDitherFadeFadedBody >> 6) == 2 && (kDitherFadeFadedShade >> 6) == 1,
          "a greyscale refresh reads each as its old flat grey");
    Check(FadeCount(kDitherFadeBody, 100, 100, 200) == 29 && FadeCount(kDitherFadeBody, 200, 100, 200) == 0 &&
              FadeCount(kDitherFadeBody, 150, 100, 200) == 15 && FadeCount(kDitherFadeBody, 50, 100, 200) == 29 &&
              FadeCount(kDitherFadeBody, 250, 100, 200) == 0,
          "the body: 29 of 64 at the top to black at the feet, held past either end");
    bool darker = true;
    for (int row = 100; row <= 200; ++row) {
        darker = darker && FadeCount(kDitherFadeShade, row, 100, 200) <= FadeCount(kDitherFadeBody, row, 100, 200) &&
                 FadeCount(kDitherFadeFadedShade, row, 100, 200) <= FadeCount(kDitherFadeFadedBody, row, 100, 200) &&
                 FadeCount(kDitherFadeBody, row, 100, 200) < FadeCount(kDitherFadeFadedBody, row, 100, 200);
    }
    Check(darker, "the turned side is never lighter than the body, and a previous chat's mascot is lighter than today's");
    // A fade's pixel follows the phase and the inverted glass as every dither does: at its flat count it is the code's own pattern,
    // flipped when inverted.
    bool follows = true;
    for (const uint8_t code : {kDitherFadeBody, kDitherFadeShade, kDitherFadeFadedBody, kDitherFadeFadedShade}) {
        for (int phase = 0; phase < kDitherPhases; ++phase) {
            for (int row = 0; row < 8; ++row) {
                for (int column = 0; column < 8; ++column) {
                    follows = follows && FadeWhite(WhiteCount(code), column, row, phase, false) == OneBitWhite(code, column, row, phase) &&
                              FadeWhite(WhiteCount(code), column, row, phase, true) == !OneBitWhite(code, column, row, phase);
                }
            }
        }
    }
    Check(follows, "a fade's pixel shifts with the phase and flips on the inverted glass, as every dither does");
    bool blocks = true;
    for (int row = 0; row < 32; ++row) {
        for (int column = 0; column < 32; ++column) {
            blocks = blocks && FadeWhite(29, column, row, 0, false, 4) == FadeWhite(29, column - column % 4, row - row % 4, 0, false, 4) &&
                     FadeWhite(29, column, row, 0, false, 4) == BayerWhite(29, column / 4, row / 4);
        }
    }
    Check(blocks, "at dot 4 each of the fade's dots is a 4 x 4 block of glass pixels, the Bayer at a quarter the scale");
    Check(WhiteCount(kDitherFadeBody) == 16 && WhiteCount(kDitherFadeShade) == 0 && WhiteCount(kDitherFadeFadedBody) == 48 &&
              WhiteCount(kDitherFadeFadedShade) == 16,
          "with no fade known, each draws its old flat grey");
}

// A frame of two mascots a row apart: each found as its own unbroken run, from the middle of its box.
void TestFadeRun()
{
    constexpr int kW = 8, kH = 40;
    uint8_t frame[kW * kH];
    for (uint8_t &p : frame) {
        p = 0xFF;
    }
    for (int y = 5; y <= 14; ++y) {
        frame[y * kW + 3] = kDitherFadeBody;
    }
    for (int y = 20; y <= 30; ++y) {
        frame[y * kW + 4] = y < 25 ? kDitherFadeShade : kDitherFadeBody;
    }
    int top = 0, bottom = -1;
    FindFadeRun(frame, kW, kH, 6, 13, &top, &bottom);
    Check(top == 5 && bottom == 14, "the first mascot's rows, found from its box");
    FindFadeRun(frame, kW, kH, 18, 28, &top, &bottom);
    Check(top == 20 && bottom == 30, "the next one's, past the row between them that holds none");
    FindFadeRun(frame, kW, kH, 0, 2, &top, &bottom);
    Check(top == 5 && bottom == 14, "a mascot jumped out of its box is found within a box's height of it");
    for (uint8_t &p : frame) {
        p = 0xFF;
    }
    FindFadeRun(frame, kW, kH, 6, 13, &top, &bottom);
    Check(bottom < top, "no mascot drawn: none found");
}

static_assert(PartialsCounted(PartialCounting::kTypingOnly, false, 2) == 0 && !PartialsOverLimit(20, 0, 20),
              "the counting rules are constexpr");
static_assert(kUncountedPartialLimit == 60 && PartialsOverLimit(60, 1, kUncountedPartialLimit) && !PartialsOverLimit(59, 1, kUncountedPartialLimit),
              "the ceiling is 60 uncounted partials");
static_assert(OneBitWhite(kDitherDark, 0, 0) && !OneBitWhite(kDitherDark, 1, 1) && FadeCount(kDitherFadeBody, 0, 0, 10) == 29,
              "the rules are constexpr");

}  // namespace

int main()
{
    TestDither();
    TestOneDither();
    TestFades();
    TestFadeRun();
    TestSparseDither();
    TestThreshold();
    TestInverted();
    TestFillCode();
    TestFlashWait();
    TestPartialCounting();
    std::printf("glass_rules: %d of %d checks pass\n", s_checks - s_failures, s_checks);
    return s_failures == 0 ? 0 : 1;
}
