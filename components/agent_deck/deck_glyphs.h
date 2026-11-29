// The words the bridge sends, folded to what the glass can draw: Bitcount's text sizes hold ASCII, Latin-1, Latin Extended-A,
// – — ‘ ’ “ ” • … and € (components/ui/fonts/bitcount/make_fonts.sh). A character outside them becomes a stand-in as its record
// arrives — an arrow its ASCII, ≤ ≥ ≠ theirs, an odd space a space; a control character, a mark or an emoji with no meaning in words is dropped; any
// other character is `?` — so the glass never draws LVGL's placeholder box (the person, 2026-11-29; STICKY_DESIGN_TOKENS §3).
// No LVGL and no board here: tests/host checks it on the computer.

#pragma once

#include <cstddef>
#include <cstdint>

namespace agent_deck::glyphs {

// Whether the text sizes draw code point `c`.
// Bitcount has no glyph for six code points inside those ranges — the soft hyphen, the IJ ligatures, kra, ŉ and the long s —
// so they are stand-ins too. tests/host checks every code point here against the compiled fonts.
constexpr bool Drawn(uint32_t c)
{
    if (c == 0xAD || c == 0x132 || c == 0x133 || c == 0x138 || c == 0x149 || c == 0x17F) {
        return false;
    }
    return c == '\n' || c == '\t' || (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0x17F) || c == 0x2013 || c == 0x2014 ||
           c == 0x2018 || c == 0x2019 || c == 0x201C || c == 0x201D || c == 0x2022 || c == 0x2026 || c == 0x20AC;
}

// What stands in for `c`, which the glass does not draw: the ASCII that says it, "" to drop it, or nullptr for `?`.
constexpr const char *StandIn(uint32_t c)
{
    switch (c) {
    case 0xAD: return "";  // the soft hyphen: a break hint, nothing to draw
    case 0x132: return "IJ";
    case 0x133: return "ij";
    case 0x138: return "k";
    case 0x149: return "'n";
    case 0x17F: return "s";
    case 0x7F: return "";  // DEL
    case 0x2190: return "<-";
    case 0x2192: return "->";
    case 0x2191: return "^";
    case 0x2193: return "v";
    case 0x2194: return "<->";
    case 0x21D0: return "<=";
    case 0x21D2: return "=>";
    case 0x21D4: return "<=>";
    case 0x2264: return "<=";
    case 0x2265: return ">=";
    case 0x2260: return "!=";
    case 0x2248: return "~";
    case 0x2212: return "-";
    case 0x2010:
    case 0x2011: return "-";
    case 0x201A: return ",";
    case 0x201E:
    case 0x2033: return "\"";
    case 0x2032: return "'";
    case 0x2715:
    case 0x2717:
    case 0x2718: return "x";
    default: break;
    }
    if (c < 0x20 || (c >= 0x80 && c < 0xA0)) return "";               // control characters, \r among them: nothing to draw
    if (c >= 0x2000 && c <= 0x200A) return " ";                       // the typographic spaces
    if ((c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF) return "";  // zero-width and direction marks
    if (c >= 0xFE00 && c <= 0xFE0F) return "";                        // variation selectors
    if ((c >= 0x2600 && c <= 0x27BF) || (c >= 0x2B00 && c <= 0x2BFF) || (c >= 0x1F000 && c <= 0x1FAFF)) {
        return "";                                                    // marks, dingbats and emoji: a ✓ or a 🚀 says nothing in words
    }
    return nullptr;
}

// Folds `s` in place: every stand-in is no longer than the character it replaces, so the string never grows. A dropped
// character leaves no double space behind. An invalid byte is `?`.
inline void Fold(char *s)
{
    if (s == nullptr) {
        return;
    }
    const unsigned char *in = reinterpret_cast<const unsigned char *>(s);
    char *out = s;
    while (*in != 0) {
        const unsigned char b = *in;
        uint32_t c = b;
        size_t n = 1;
        unsigned char lo = 0x80, hi = 0xBF;  // the second byte's range: narrower after E0, ED, F0 and F4 (UTF-8, RFC 3629 section 4)
        if (b >= 0xF0 && b <= 0xF4) {
            c = b & 0x07u, n = 4;
            lo = b == 0xF0 ? 0x90 : 0x80;
            hi = b == 0xF4 ? 0x8F : 0xBF;
        } else if (b >= 0xE0 && b <= 0xEF) {
            c = b & 0x0Fu, n = 3;
            lo = b == 0xE0 ? 0xA0 : 0x80;
            hi = b == 0xED ? 0x9F : 0xBF;  // never a surrogate
        } else if (b >= 0xC2 && b <= 0xDF) {
            c = b & 0x1Fu, n = 2;
        } else if (b >= 0x80) {
            n = 0;  // a continuation on its own, an overlong lead (C0, C1) or past F4
        }
        bool valid = n > 0;
        for (size_t i = 1; valid && i < n; ++i) {
            valid = i == 1 ? in[i] >= lo && in[i] <= hi : (in[i] & 0xC0u) == 0x80u;
            c = (c << 6) | (in[i] & 0x3Fu);
        }
        if (!valid) {
            *out++ = '?';
            ++in;
            continue;
        }
        if (Drawn(c)) {
            for (size_t i = 0; i < n; ++i) {
                *out++ = static_cast<char>(in[i]);
            }
        } else if (const char *stand = StandIn(c)) {
            for (const char *p = stand; *p != 0; ++p) {
                *out++ = *p;
            }
            if (*stand == 0 && (out == s || out[-1] == ' ') && in[n] == ' ') {
                ++in;  // the space after a dropped mark goes with it
            }
        } else {
            *out++ = '?';
        }
        in += n;
    }
    *out = 0;
}

}  // namespace agent_deck::glyphs
