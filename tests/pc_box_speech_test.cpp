// pc_box_speech_test.cpp — the PC box grid's spoken line, driven through the
// real spoken layer and a synthetic guest image.
//
// This is the harness §17.6/§17.7 said did not exist. It links the real
// `src/accessibility/emerald_a11y.cpp` (not a copy, and not an extracted
// lookalike) and supplies only what the engine would: a guest memory image
// (`Mem::current`), the touch core's scene (`touch::core`), a no-op touch frame
// and the two mod-hook registrations the text probe calls. Commands go in
// through the public `push_action` and the public `input_frame`, and the line
// comes out through the public speech sink — the same path the pad's read key
// uses.
//
// Two failures are pinned, each from the pass that claimed them fixed:
//
//   1. `read` — the read key on the PC box grid returned only "PC storage."
//      The grid is drawn by the storage system, not a ListMenu, so it is
//      neither `menu.live` nor `list.live`, and `status_text` had no Storage
//      case: the box name, slot and nickname the cursor moves already spoke
//      were missing from the read. The old code prints "PC storage." and the
//      checks below fail on the box/slot/nickname.
//
//   2. `bounds` — `storage_speech` used `currentBox` as an index with no bound.
//      `TOTAL_BOXES_COUNT` is 14 (pokemon_storage_system.h), so a value of 200
//      reads `boxNames` past the end of the storage struct into unrelated
//      EWRAM. The fixture writes "BOX14" into box 13 and leaves the bytes the
//      old index would reach as zero, so the old code says "Box 201" (the
//      fallback for an unnamed box) while the fixed code says "BOX14". Same
//      test file, built against `0ecbff7^`, fails both checks.
//
// Build (CMake: emerald_pc_box_speech_test; two CTest entries):
//   g++ -std=c++20 -Isrc -I<engine>/src/{armv4t,gba,runtime,debug} \
//       tests/pc_box_speech_test.cpp src/accessibility/emerald_a11y.cpp \
//       src/accessibility/emerald_{cues,nav,puzzle,map_names,terrain,trick_house}.cpp \
//       src/accessibility/emerald_text_filter.cpp ...

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "accessibility/emerald_a11y.h"
#include "touch/emerald_guest.h"
#include "touch/emerald_scene.h"
#include "touch/emerald_touch.h"

#include "mod_function_hooks.h"   // the text probe's two engine registrations
#include "runtime_arm.h"          // g_runtime_state_epoch
#include "touch_input.h"          // gbarecomp::TouchFrameInfo

namespace a11y = emerald::accessibility;

// ── Guest image ──────────────────────────────────────────────────────────

static std::vector<std::uint8_t> g_ew(0x40000);
static std::vector<std::uint8_t> g_iw(0x8000);
static std::vector<std::uint8_t> g_rom(0x1000);

namespace emerald::guest {
Mem Mem::current() {
    Mem m;
    m.ewram = g_ew.data();
    m.iwram = g_iw.data();
    m.rom = g_rom.data();
    m.rom_size = g_rom.size();
    m.io = g_ew.data();
    return m;
}
}  // namespace emerald::guest

// ── What the engine supplies and this test does not exercise ─────────────

namespace emerald::touch {
Core& core() {
    static Core c;
    return c;
}
std::uint16_t input_frame(const gbarecomp::TouchFrameInfo*) { return 0; }
int tcp_command(const char*, void (*)(void*, const char*, std::size_t), void*) { return 0; }
const char* scene_name(SceneKind) { return "storage"; }
}  // namespace emerald::touch

extern "C" {
unsigned long long g_runtime_state_epoch = 0;
}
extern "C" int gba_mod_register_function_entry_plugin(const char*, std::uint32_t, int,
                                                      GBAModFunctionEntryCallback) {
    return 0;
}
extern "C" int gba_mod_set_function_hook_enabled(const char*, int) { return 0; }

// ── Speech capture ───────────────────────────────────────────────────────

static std::vector<std::string> g_said;

static void capture(const char* text, int) {
    if (text && *text) g_said.emplace_back(text);
}

// ── Snapshot layout (all from src/accessibility/emerald_a11y.cpp) ────────

static constexpr std::uint32_t kStoragePtr = 0x03005D94;  // gPokemonStoragePtr
static constexpr std::uint32_t kCursorArea = 0x02039D78;  // sCursorArea
static constexpr std::uint32_t kCursorPos = 0x02039D79;   // sCursorPosition
static constexpr std::uint32_t kStore = 0x02010000;       // our storage struct
static constexpr std::uint32_t kBoxes = 0x0004;
static constexpr std::uint32_t kBoxNames = 0x8344;
static constexpr std::uint32_t kBoxMonSize = 0x50;
static constexpr int kSlots = 30;

static std::uint8_t* at(std::uint32_t a) {
    if (a >= 0x02000000u && a < 0x02040000u) return g_ew.data() + (a - 0x02000000u);
    if (a >= 0x03000000u && a < 0x03008000u) return g_iw.data() + (a - 0x03000000u);
    return g_rom.data() + (a - 0x08000000u);
}
static void w8(std::uint32_t a, unsigned v) { *at(a) = static_cast<std::uint8_t>(v); }
static void w16(std::uint32_t a, unsigned v) { w8(a, v & 0xFF); w8(a + 1, (v >> 8) & 0xFF); }
static void w32(std::uint32_t a, std::uint32_t v) { w16(a, v & 0xFFFF); w16(a + 2, v >> 16); }

// The Gen III charmap subset this test needs (charmap.txt): space 0x00,
// digits 0xA1, '.', uppercase 0xBB.., lowercase 0xD5.., terminator 0xFF.
static void name_at(std::uint32_t a, const char* text, std::size_t field) {
    std::size_t i = 0;
    for (; text[i] && i + 1 < field; ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        std::uint8_t v = 0x00;
        if (ch >= 'A' && ch <= 'Z') v = static_cast<std::uint8_t>(0xBB + (ch - 'A'));
        else if (ch >= 'a' && ch <= 'z') v = static_cast<std::uint8_t>(0xD5 + (ch - 'a'));
        else if (ch >= '0' && ch <= '9') v = static_cast<std::uint8_t>(0xA1 + (ch - '0'));
        else if (ch == '.') v = 0xAD;
        else if (ch != ' ') std::fprintf(stderr, "test bug: cannot encode '%c'\n", ch);
        w8(a + static_cast<std::uint32_t>(i), v);
    }
    for (; i < field; ++i) w8(a + static_cast<std::uint32_t>(i), 0xFF);
}

static void reset_guest() {
    std::fill(g_ew.begin(), g_ew.end(), 0);
    std::fill(g_iw.begin(), g_iw.end(), 0);
    std::fill(g_rom.begin(), g_rom.end(), 0);
    w32(kStoragePtr, kStore);
    w8(kCursorArea, 0);   // CURSOR_AREA_IN_BOX
    w8(kCursorPos, 0);
}

static void box_name(int box, const char* name) {
    name_at(kStore + kBoxNames + static_cast<std::uint32_t>(box) * 9, name, 9);
}
static void mon_name(int box, int slot, const char* nick) {
    const std::uint32_t mon = kStore + kBoxes +
        static_cast<std::uint32_t>(box * kSlots + slot) * kBoxMonSize;
    name_at(mon + 0x08, nick, 10);   // struct BoxPokemon::nickname
}
static void cursor(int area, int pos) {
    w8(kCursorArea, static_cast<unsigned>(area));
    w8(kCursorPos, static_cast<unsigned>(pos));
}

// ── Driving the read key through the real frame loop ─────────────────────

static int g_frame = 100;

static std::string press_read() {
    emerald::touch::Core& c = emerald::touch::core();
    c.scene = emerald::touch::SceneState{};
    c.scene.kind = emerald::touch::SceneKind::Storage;
    gbarecomp::TouchFrameInfo frame;
    frame.frame_count = static_cast<std::uint64_t>(++g_frame);
    frame.host_keyinput = 0x03FF;
    g_said.clear();
    a11y::push_action(a11y::Action::ReadStatus);
    a11y::input_frame(&frame);
    // The read line is spoken by consume_actions before watch() adds its own
    // cursor line for the same frame, so the first line naming the slot (or the
    // bare storage line) is the read's answer.
    std::string line;
    for (const std::string& s : g_said) {
        if (s.find("Slot ") != std::string::npos || s == "PC storage.") {
            line = s;
            break;
        }
    }
    return line;
}

static int g_checks = 0;
static int g_fails = 0;
static void check(const char* what, bool ok) {
    ++g_checks;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_fails;
}
static bool has(const std::string& s, const char* part) {
    return s.find(part) != std::string::npos;
}

// ── Test 1: the read key names the box, the slot and its occupant ────────

static void test_read() {
    reset_guest();
    box_name(0, "BOX1");
    mon_name(0, 5, "TORCHIC");
    cursor(0, 5);
    const std::string nick = press_read();
    std::printf("read (occupant): %s\n", nick.c_str());
    check("read says it is PC storage", has(nick, "PC storage."));
    check("read names the box", has(nick, "BOX1"));
    check("read names the slot", has(nick, "Slot 6 of 30"));
    check("read names the occupant", has(nick, "TORCHIC"));

    reset_guest();
    box_name(0, "BOX1");
    cursor(0, 12);
    const std::string empty = press_read();
    std::printf("read (empty): %s\n", empty.c_str());
    check("read says the slot is empty", has(empty, "Slot 13 of 30, empty"));
    check("an empty slot is still a storage read", has(empty, "PC storage."));
}

// ── Test 2: an out-of-range currentBox is bounded, not indexed out ───────

static void test_bounds() {
    reset_guest();
    box_name(13, "BOX14");
    w8(kStore, 200);            // currentBox, past TOTAL_BOXES_COUNT (14)
    cursor(0, 0);
    const std::string line = a11y::storage_box_speech();
    std::printf("bounds (currentBox=200): %s\n", line.c_str());
    check("an out-of-range box reads the last box", has(line, "BOX14"));
    check("an out-of-range box does not fall back to a fabricated name",
          !has(line, "Box 201"));
    check("an out-of-range box still names a real slot", has(line, "Slot 1 of 30"));
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    a11y::install_sink(&capture, nullptr, nullptr);
    a11y::enable(true);
    if (mode == "read") {
        test_read();
    } else if (mode == "bounds") {
        test_bounds();
    } else {
        std::printf("usage: %s read|bounds\n", argv[0]);
        return 2;
    }
    if (g_fails == 0) {
        std::printf("pc_box_speech_test %s: %d checks passed\n", mode.c_str(), g_checks);
        return 0;
    }
    std::printf("pc_box_speech_test %s: %d of %d checks FAILED\n", mode.c_str(), g_fails,
                g_checks);
    return 1;
}
