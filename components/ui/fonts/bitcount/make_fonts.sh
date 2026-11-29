#!/usr/bin/env bash
# Regenerates the Bitcount fonts in this folder with lv_font_conv, one bit a pixel, every size and weight the type scale
# compiles (STICKY_DESIGN_TOKENS §3). The text sizes, 26 to 80 px, take ASCII, Latin-1 and Latin Extended-A — the accented
# letters a name or a session's title may carry — and · ° × – — ‘ ’ “ ” • … € ; the clock's sizes, 100 px and up, take the
# space, the figures and the colon. A character Bitcount lacks (an arrow, a check mark, an emoji) is never drawn: the deck
# swaps it for a stand-in as its text arrives (deck_link.cpp). Run from this folder: bash make_fonts.sh — it needs Node and the
# network, to fetch lv_font_conv at the pinned version.
set -euo pipefail
cd "$(dirname "$0")"

CONV="npx --yes lv_font_conv@1.5.3"
TEXT="0x20-0x7E,0xA0-0x17F,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026,0x20AC"
CLOCK="0x20,0x30-0x3A"

# The line box is ASCII's: lv_font_conv sizes a font's line to its tallest glyph, and an accented capital or a cedilla would
# grow every line on every screen. So each font keeps the line height and baseline its ASCII range alone gives, and an
# accent draws into the line box's leading above (ui::FitLineBox).
ASCII="0x20-0x7E"
font() {  # weight, size, face, range
    local name="bitcount_$1_$2"
    $CONV --no-compress --no-prefilter --bpp 1 --size "$2" --font "$3" -r "$4" --format lvgl \
        --force-fast-kern-format --lv-font-name "$name" -o "$name.c"
    if [ "$4" = "$TEXT" ]; then
        local probe
        probe="$(mktemp -t bitcount).c"
        $CONV --no-compress --no-prefilter --bpp 1 --size "$2" --font "$3" -r "$ASCII" --format lvgl \
            --force-fast-kern-format --lv-font-name probe -o "$probe"
        local height base
        height="$(sed -n 's/.*\.line_height = \([0-9]*\),.*/\1/p' "$probe")"
        base="$(sed -n 's/.*\.base_line = \([0-9-]*\),.*/\1/p' "$probe")"
        sed -i.bak -e "s/\.line_height = [0-9]*,/.line_height = $height,/" -e "s/\.base_line = [0-9-]*,/.base_line = $base,/" "$name.c"
        rm -f "$name.c.bak" "$probe"
    fi
}

for size in 26 30; do font 400 "$size" BitcountSingle-Regular.ttf "$TEXT"; done
for size in 26 30 40 50 60 70 80; do
    font 600 "$size" BitcountSingle-SemiBold.ttf "$TEXT"
    font 700 "$size" BitcountSingle-Bold.ttf "$TEXT"
done
for size in 100 120 160; do
    font 600 "$size" BitcountSingle-SemiBold.ttf "$CLOCK"
    font 700 "$size" BitcountSingle-Bold.ttf "$CLOCK"
done
