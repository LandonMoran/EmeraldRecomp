// tests/text_decode_test.cpp — the charmap decoder, without an emulator.
//
// The spoken layer reads two charmap strings per message: the one passed to
// AddTextPrinter and the one in gStringVar4. A decoder bug is a speech bug, and
// the only way to check it without a ROM is to feed it literal bytes, which is
// what src/accessibility/emerald_text_decode.h exists for. Every expectation
// below is taken from the decomp's charmap.txt and src/text.c RenderText.
//
// Build: g++ -std=c++20 -Isrc tests/text_decode_test.cpp -o text_decode_test

#include <cstdio>
#include <string>
#include <vector>

#include "accessibility/emerald_text_decode.h"

namespace {

int g_failures = 0;

struct Bytes {
    std::vector<std::uint8_t> v;
    std::uint8_t operator()(std::size_t i) const {
        return i < v.size() ? v[i] : 0xFF;   // EOS past the end, like the game
    }
};

// Plain ASCII to charmap bytes, so a test can spell the line it means.
std::vector<std::uint8_t> ascii(const std::string& text) {
    std::vector<std::uint8_t> v;
    for (char ch : text) {
        if (ch == ' ') v.push_back(0x00);
        else if (ch >= 'A' && ch <= 'Z') v.push_back(static_cast<std::uint8_t>(0xBB + (ch - 'A')));
        else if (ch >= 'a' && ch <= 'z') v.push_back(static_cast<std::uint8_t>(0xD5 + (ch - 'a')));
        else if (ch >= '0' && ch <= '9') v.push_back(static_cast<std::uint8_t>(0xA1 + (ch - '0')));
        else {
            std::fprintf(stderr, "test bug: cannot encode '%c'\n", ch);
            ++g_failures;
        }
    }
    return v;
}

void expect(const char* what, const std::string& got, const std::string& want) {
    if (got == want) return;
    std::fprintf(stderr, "FAIL %s\n  got:  \"%s\"\n  want: \"%s\"\n", what, got.c_str(),
                 want.c_str());
    ++g_failures;
}

void expect_int(const char* what, int got, int want) {
    if (got == want) return;
    std::fprintf(stderr, "FAIL %s: got %d, want %d\n", what, got, want);
    ++g_failures;
}

std::string decode(const Bytes& b, bool keep_line_breaks = false) {
    return emerald::accessibility::decode_charmap(b, b.v.size() + 4, keep_line_breaks);
}

}  // namespace

int main() {
    using emerald::accessibility::text_control_code_params;

    // ── Control-code lengths, straight from RenderText ───────────────────
    expect_int("COLOR has one parameter", text_control_code_params(0x01), 1);
    expect_int("COLOR_HIGHLIGHT_SHADOW has three", text_control_code_params(0x04), 3);
    expect_int("PAUSE has one", text_control_code_params(0x08), 1);
    expect_int("PLAY_BGM has a 16-bit id", text_control_code_params(0x0B), 2);
    expect_int("PLAY_SE has a 16-bit id", text_control_code_params(0x10), 2);
    expect_int("CLEAR has one (width)", text_control_code_params(0x11), 1);
    expect_int("CLEAR_TO has one (x)", text_control_code_params(0x13), 1);
    expect_int("PAUSE_UNTIL_PRESS has none", text_control_code_params(0x09), 0);
    expect_int("RESET_FONT has none", text_control_code_params(0x07), 0);
    expect_int("PAUSE_MUSIC has none", text_control_code_params(0x17), 0);

    // ── A colour code is skipped whole, not spelled out ──────────────────
    {
        // 0xFC COLOR_HIGHLIGHT_SHADOW <fg> <bg> <shadow> then "HI". A one-byte
        // skip left <bg> and <shadow> to be spoken as characters.
        Bytes b;
        b.v = {0xFC, 0x04, 0x11, 0x12, 0x13};
        const auto tail = ascii("HI");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("colour+highlight+shadow is invisible", decode(b), "HI");
    }

    // ── A sound id is two bytes, and its high byte is not text ───────────
    // 0xBB is 'A' in the charmap, so a one-byte skip would speak "AX" / "AY".
    {
        Bytes b;
        b.v = {0xFC, 0x0B, 0x41, 0xBB};   // PLAY_BGM 0xBB41
        const auto tail = ascii("X");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("BGM id 0xBB41 leaves no letter behind", decode(b), "X");
    }
    {
        Bytes b;
        b.v = {0xFC, 0x10, 0x41, 0xBB};   // PLAY_SE 0xBB41
        const auto tail = ascii("Y");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("SE id 0xBB41 leaves no letter behind", decode(b), "Y");
    }

    // ── A placeholder takes its one id byte ──────────────────────────────
    {
        Bytes b;
        b.v = {0xFD, 0x05};
        const auto tail = ascii("Z");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("string placeholder is skipped", decode(b), "Z");
    }

    // ── Symbols that carry meaning are spoken, not dropped ───────────────
    {
        // "TATE & LIZA" — Mossdeep Gym / Mossdeep City.
        Bytes b;
        b.v = ascii("TATE ");
        b.v.push_back(0x2D);   // &
        const auto tail = ascii(" LIZA");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("& is spoken as 'and'", decode(b), "TATE and LIZA");
    }
    {
        // "the + Control Pad" — Mauville Bike Shop.
        Bytes b;
        b.v = ascii("the ");
        b.v.push_back(0x2E);   // +
        const auto tail = ascii(" Control Pad");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("+ is spoken as 'plus'", decode(b), "the plus Control Pad");
    }
    {
        // "about 70% of" — Slateport museum. '%' used to vanish, so the line
        // said "about 70 of the sea".
        Bytes b;
        b.v = ascii("about 70");
        b.v.push_back(0x5B);   // %
        const auto tail = ascii(" of");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("% is spoken as 'percent'", decode(b), "about 70 percent of");
    }
    {
        Bytes b;
        b.v = ascii("1 ");
        b.v.push_back(0x35);   // =
        const auto tail = ascii(" 2");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("= is spoken", decode(b), "1 equals 2");
    }

    // ── Layout: newline, scroll and page break ───────────────────────────
    {
        // The intro's page ends with a closing quote: “POKéMON.” then CLEAR.
        // The quote's last UTF-8 byte is 0x9D, so a byte-only check added a
        // second full stop after the one inside the quotes.
        Bytes b;
        b.v = {0xBB, 0xAD, 0xB2, 0xFB, 0xBC};   // "A.”" CLEAR "B"
        expect("page break after a closing quote does not add a full stop", decode(b),
               "A.\xE2\x80\x9D B");
    }
    {
        Bytes b;
        b.v = {0xBB, 0xFE, 0xBC};   // "A\nB"
        expect("newline is a space when lines are joined", decode(b), "A B");
        expect("newline survives when asked for", decode(b, true), "A\nB");
    }
    {
        Bytes b;
        b.v = {0xBB, 0xFB, 0xBC};   // "A" CLEAR "B"
        expect("page break ends the sentence", decode(b), "A. B");
    }
    {
        Bytes b;
        b.v = {0xBB, 0xAD, 0xFB, 0xBC};   // "A." CLEAR "B"
        expect("page break after a full stop does not double it", decode(b), "A. B");
    }
    {
        Bytes b;
        b.v = {0xBB, 0xFA, 0xBC};   // CHAR_PROMPT_SCROLL
        expect("scroll prompt is a space", decode(b), "A B");
    }

    // ── Glyphs with a spoken form ────────────────────────────────────────
    {
        Bytes b;
        b.v = {0xBB, 0xB5, 0x00, 0xB6};   // "A♂ ♀"
        expect("gender glyphs are words", decode(b), "Amale female");
    }
    {
        Bytes b;
        b.v = {0x1B};   // é
        expect("é is UTF-8", decode(b), "\xC3\xA9");
    }
    {
        // A menu cursor arrow is a glyph, not a word: dropping it is correct.
        Bytes b;
        b.v = {0xEF, 0xBB};
        expect("cursor glyph is dropped", decode(b), "A");
    }

    // ── Ends and bounds ──────────────────────────────────────────────────
    {
        Bytes b;
        b.v = ascii("ABC");
        expect("max_len bounds the read",
               emerald::accessibility::decode_charmap(b, 2), "AB");
    }
    {
        Bytes b;
        b.v = ascii("A");
        b.v.push_back(0xFF);
        const auto tail = ascii("B");
        b.v.insert(b.v.end(), tail.begin(), tail.end());
        expect("EOS stops the read", decode(b), "A");
    }
    {
        Bytes b;
        b.v = {0x00, 0x00, 0xBB, 0x00};   // "  A "
        expect("edges are trimmed", decode(b), "A");
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "text decode: %d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("text decode: ok\n");
    return 0;
}
