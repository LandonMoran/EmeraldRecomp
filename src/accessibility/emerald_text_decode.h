// emerald_text_decode.h — Gen III charmap decoding, independent of the bus.
//
// The spoken layer reads two kinds of string: the one handed to AddTextPrinter
// and the one sitting in gStringVar4. Both are charmap bytes, and both are
// decoded here through a caller-supplied byte reader, so the decoder can be
// tested against a literal string instead of a running emulator.
//
// The table of characters and the control-code lengths are the decomp's own
// (charmap.txt and src/text.c RenderText); the comments below name the case
// each length comes from.
//
// A character this table does not know is dropped rather than spelled as a
// glyph, which is right for the cursor arrows and the JIS block that English
// text never contains - but it is why the symbols below are listed explicitly:
// dropping '&' turned "TATE & LIZA" into "TATE  LIZA", and dropping '%'
// turned "70% of the sea" into "70 of the sea".

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace emerald::accessibility {

// EXT_CTRL_CODE parameters, after the 0xFC command byte (src/text.c, RenderText).
// An unknown command consumes nothing, which matches the codes that only change
// state (reset font, pause until press, wait for SE, fill window, music pause).
constexpr int text_control_code_params(std::uint8_t cmd) {
    switch (cmd) {
        case 0x04:  // COLOR_HIGHLIGHT_SHADOW: three color bytes
            return 3;
        // PLAY_BGM (0x0B) and PLAY_SE (0x10) carry a 16-bit song or SE id, two
        // bytes: `currChar = *currentChar++; currChar |= *currentChar++ << 8`.
        // Reading only one left the high byte in the stream, and the decoder
        // then tried to speak it as a character.
        case 0x0B:
        case 0x10:
            return 2;
        case 0x01:  // COLOR
        case 0x02:  // HIGHLIGHT
        case 0x03:  // SHADOW
        case 0x05:  // PALETTE
        case 0x06:  // FONT
        case 0x08:  // PAUSE (frames)
        case 0x0C:  // ESCAPE
        case 0x0D:  // SHIFT_RIGHT (pixels)
        case 0x0E:  // SHIFT_DOWN (pixels)
        case 0x11:  // CLEAR (width)
        case 0x12:  // SKIP (x)
        case 0x13:  // CLEAR_TO (x)
        case 0x14:  // MIN_LETTER_SPACING
            return 1;
        default:
            return 0;
    }
}

namespace text_detail {

// Leading and trailing spaces/newlines are layout, not words.
inline void trim(std::string* s) {
    std::size_t begin = 0, end = s->size();
    while (begin < end && ((*s)[begin] == ' ' || (*s)[begin] == '\n')) ++begin;
    while (end > begin && ((*s)[end - 1] == ' ' || (*s)[end - 1] == '\n')) --end;
    if (begin == 0 && end == s->size()) return;
    *s = s->substr(begin, end - begin);
}

}  // namespace text_detail

// Decode `max_len` charmap bytes. `read` is called with a byte offset; it may be
// asked for offsets past max_len (a control code's parameters, a placeholder),
// exactly as the original bus read was.
template <class Read>
std::string decode_charmap(Read read, std::size_t max_len, bool keep_line_breaks = false) {
    std::string out;
    for (std::size_t i = 0; i < max_len; ++i) {
        const std::uint8_t c = read(i);
        if (c == 0xFF) break;   // EOS
        if (c == 0xFC || c == 0xFD) {
            const std::uint8_t cmd = read(i + 1);
            // FD is a string placeholder and takes its one byte id; FC takes the
            // command byte plus that command's parameters. Both counts exclude
            // the 0xFC/0xFD byte itself, because the loop's ++i consumes that:
            // the placeholder used to add 2 here and the loop then skipped a
            // third byte, eating the first character after every `\v`.
            i += c == 0xFC ? 1u + static_cast<std::size_t>(text_control_code_params(cmd))
                           : 1u;
            continue;
        }
        // Line breaks and page breaks are layout, not words: a space keeps
        // "honey!It must be" from running together.
        if (c == 0xFE || c == 0xFA || c == 0xF9) {
            out += (keep_line_breaks && c == 0xFE) ? '\n' : ' ';
            continue;
        }
        if (c == 0xFB) {   // CHAR_PROMPT_CLEAR: a new box
            // A page break is also a sentence break, but only when the page did
            // not already end one. Checking `out.back()` alone is wrong for the
            // UTF-8 punctuation this decoder emits itself: a closing quote is
            // 0x9D, a right single quote 0x99 and an ellipsis 0xA6, so the
            // intro's “POKéMON.” gained a second full stop and was spoken as
            // `“POKéMON.”.` Check the whole tail.
            bool ends_sentence = false;
            if (!out.empty()) {
                const char last = out.back();
                ends_sentence = last == '.' || last == '!' || last == '?' || last == '"';
                if (!ends_sentence && out.size() >= 3) {
                    const std::string tail = out.substr(out.size() - 3);
                    ends_sentence = tail == "\xE2\x80\x9D" ||   // ”
                                    tail == "\xE2\x80\x99" ||   // ’
                                    tail == "\xE2\x80\xA6";     // …
                }
            }
            out += ends_sentence ? " " : ". ";
            continue;
        }
        if (c == 0x00) {
            out += ' ';
        } else if (c >= 0xBB && c <= 0xD4) {
            out += static_cast<char>('A' + (c - 0xBB));
        } else if (c >= 0xD5 && c <= 0xEE) {
            out += static_cast<char>('a' + (c - 0xD5));
        } else if (c >= 0xA1 && c <= 0xAA) {
            out += static_cast<char>('0' + (c - 0xA1));
        } else {
            switch (c) {
                case 0xAB: out += '!'; break;
                case 0xAC: out += '?'; break;
                case 0xAD: out += '.'; break;
                case 0xAE: out += '-'; break;
                case 0xB0: out += "\xE2\x80\xA6"; break;        // …
                case 0xB1: out += "\xE2\x80\x9C"; break;        // “
                case 0xB2: out += "\xE2\x80\x9D"; break;        // ”
                case 0xB3: out += "\xE2\x80\x98"; break;        // ‘
                case 0xB4: out += "\xE2\x80\x99"; break;        // ’
                // Gender is a font glyph (charmap: '♂' = B5, '♀' = B6). Speech
                // says the word: U+2642 is treated as emoji by several engines,
                // so "male sign" or nothing at all came out of it.
                case 0xB5: out += "male"; break;
                case 0xB6: out += "female"; break;
                case 0xB8: out += ','; break;
                case 0xBA: out += '/'; break;
                case 0x1B: out += "\xC3\xA9"; break;            // é
                case 0x5C: out += '('; break;
                case 0x5D: out += ')'; break;
                case 0xF0: out += ':'; break;
                // Symbols that carry meaning in the line and were being dropped:
                // "TATE & LIZA", "the + Control Pad", "about 70% of the sea".
                // The game already spaces them, so the word goes in without its
                // own spaces and "70% of" does not become "70  percent  of".
                case 0x2D: out += "and"; break;                 // &
                case 0x2E: out += "plus"; break;                // +
                case 0x35: out += "equals"; break;              // =
                case 0x36: out += ";"; break;                   // ;
                // "%" attaches to its number ("70%"), so the space goes before it.
                case 0x5B: out += " percent"; break;             // %
                case 0x85: out += "less than"; break;           // <
                case 0x86: out += "greater than"; break;        // >
                case 0xAF: out += ","; break;                   // ·
                case 0xB9: out += "times"; break;               // ×
                default: break;   // cursor glyphs, JIS block, ¥: nothing to say
            }
        }
    }
    text_detail::trim(&out);
    return out;
}

}  // namespace emerald::accessibility
