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
// Failures pinned here, each from the pass that found or claimed them fixed:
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
//   3. `null` — the spoken layer's own input_frame guard forwarded a null
//      frame to touch::input_frame, which dereferences it. The test records
//      the hand-off, so the pre-fix source fails without crashing the suite.
//
// Modes after §18 (same binary): `sheet` drives the save-state corner tap and
// its hotkey, `restore` bumps g_runtime_state_epoch, and `move_switch` drives
// the battle move-reorder screen.
//
// Build (CMake: emerald_pc_box_speech_test; six CTest entries):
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
namespace addr = emerald::guest::addr;

// ── Guest image ──────────────────────────────────────────────────────────

static std::vector<std::uint8_t> g_ew(0x40000);
static std::vector<std::uint8_t> g_iw(0x8000);
static std::vector<std::uint8_t> g_rom(0x600000);   // covers the BPEE name and contest tables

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

static int g_touch_frame_calls = 0;
static int g_touch_null_frames = 0;

namespace emerald::touch {
Core& core() {
    static Core c;
    return c;
}
std::uint16_t input_frame(const gbarecomp::TouchFrameInfo* f) {
    ++g_touch_frame_calls;
    if (!f) ++g_touch_null_frames;   // the real function dereferences this
    return 0;
}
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
static unsigned r8(std::uint32_t a) { return *at(a); }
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

// ── Save-state sheet and restore, through the real input_frame ───────────

static int g_slot_hotkey_calls = 0;
static void fake_slot_hotkey(int, int) { ++g_slot_hotkey_calls; }

static void overworld_scene(bool text_waiting) {
    emerald::touch::Core& c = emerald::touch::core();
    c.scene = emerald::touch::SceneState{};
    c.scene.kind = emerald::touch::SceneKind::Overworld;
    c.scene.text.waiting = text_waiting;
}

static std::string status_json() {
    std::string out;
    a11y::tcp_command("{\"cmd\":\"emerald_a11y_status\"}",
                      [](void* ctx, const char* data, std::size_t n) {
                          static_cast<std::string*>(ctx)->append(data, n);
                      },
                      &out);
    return out;
}

static gbarecomp::Gesture corner_tap() {
    gbarecomp::Gesture g;
    g.kind = gbarecomp::GestureKind::Tap;
    g.start_in_view = true;
    g.start_view_x = 8.0f;   // inside the top-left fifth of 240x160
    g.start_view_y = 8.0f;
    g.view_x = 8.0f;
    g.view_y = 8.0f;
    return g;
}

static gbarecomp::Gesture swipe_up() {
    gbarecomp::Gesture g;
    g.kind = gbarecomp::GestureKind::Swipe;
    g.swipe = gbarecomp::SwipeDirection::Up;
    g.start_in_view = true;
    g.start_view_x = 120.0f;
    g.start_view_y = 140.0f;
    g.view_x = 120.0f;
    g.view_y = 20.0f;
    return g;
}

static gbarecomp::Gesture two_finger_tap() {
    gbarecomp::Gesture g;
    g.kind = gbarecomp::GestureKind::TwoFingerTap;
    g.fingers = 2;
    g.start_in_view = true;
    g.start_view_x = 120.0f;
    g.start_view_y = 80.0f;
    return g;
}

static std::uint16_t run_frame(const gbarecomp::Gesture* gestures, std::size_t count);

static std::string read_line(emerald::touch::SceneKind kind) {
    emerald::touch::Core& c = emerald::touch::core();
    c.scene = emerald::touch::SceneState{};
    c.scene.kind = kind;
    g_said.clear();
    a11y::push_action(a11y::Action::ReadStatus);
    run_frame(nullptr, 0);
    return g_said.empty() ? std::string() : g_said.front();
}

static std::uint16_t run_frame(const gbarecomp::Gesture* gestures, std::size_t count) {
    gbarecomp::TouchFrameInfo frame;
    frame.frame_count = static_cast<std::uint64_t>(++g_frame);
    frame.host_keyinput = 0x03FF;
    frame.view_width = 240;
    frame.view_height = 160;
    frame.gestures = gestures;
    frame.gesture_count = count;
    return a11y::input_frame(&frame);
}

// The sheet is the only spoken surface opened by a gesture rather than a pad
// command, so its ordering is only visible here. Old source routed the frame's
// gesture into the game *before* deciding the sheet should open, so the tap
// that opened it also walked/pressed A, and every tap while it was up reached
// the scene underneath. It also opened during dialogue, stealing the tap that
// advances a message, and opened with no host sink at all, promising five
// gestures that could only answer "save states need the game window".
static void test_sheet() {
    reset_guest();
    overworld_scene(false);
    a11y::install_slot_hotkey(nullptr);
    gbarecomp::Gesture tap = corner_tap();
    int calls = g_touch_frame_calls;
    run_frame(&tap, 1);
    check("a corner tap without a state sink does not open a sheet that cannot save",
          !has(status_json(), "\"state_menu\":true"));
    check("that tap is still the game's when the sheet is unavailable",
          g_touch_frame_calls == calls + 1);
    // Old source opened the sheet here anyway. Close it so the next checks
    // measure their own behavior instead of inheriting this one.
    if (has(status_json(), "\"state_menu\":true")) {
        gbarecomp::Gesture close = two_finger_tap();
        run_frame(&close, 1);
    }

    a11y::install_slot_hotkey(&fake_slot_hotkey);
    overworld_scene(false);
    calls = g_touch_frame_calls;
    run_frame(&tap, 1);
    check("a corner tap opens the save sheet", has(status_json(), "\"state_menu\":true"));
    check("the opening tap never reaches the game", g_touch_frame_calls == calls);

    calls = g_touch_frame_calls;
    run_frame(nullptr, 0);
    check("no game input is produced while the sheet owns the screen",
          g_touch_frame_calls == calls);

    // A keyboard-only host opens the sheet with the State Menu hotkey, so that
    // hotkey must still work while the sheet is up or the player is trapped.
    a11y::push_action(a11y::Action::StateMenu);
    run_frame(nullptr, 0);
    check("the State Menu hotkey closes the sheet it opened",
          !has(status_json(), "\"state_menu\":true"));

    overworld_scene(false);
    run_frame(&tap, 1);   // reopen for the gesture checks
    gbarecomp::Gesture two = two_finger_tap();
    calls = g_touch_frame_calls;
    run_frame(&two, 1);
    check("a two-finger tap closes the sheet",
          !has(status_json(), "\"state_menu\":true"));
    check("closing the sheet does not press anything in the game",
          g_touch_frame_calls == calls);
    check("the sheet never started a save of its own", g_slot_hotkey_calls == 0);

    // A multitouch frame can report a tap and a swipe together. The sheet must
    // act on one: the old loop started a save from the tap and then a load from
    // the swipe, so one touch could overwrite a slot and immediately load it.
    overworld_scene(false);
    run_frame(&tap, 1);   // reopen
    g_slot_hotkey_calls = 0;
    const gbarecomp::Gesture both[] = {corner_tap(), swipe_up()};
    run_frame(both, 2);
    check("one multitouch frame cannot start both a save and a load",
          g_slot_hotkey_calls == 1);
    check("the first gesture closes the sheet",
          !has(status_json(), "\"state_menu\":true"));

    // A cutscene holds sLockFieldControls without necessarily leaving a text
    // box up. The sheet is a field action; it must not steal that tap either.
    overworld_scene(false);
    emerald::touch::core().scene.field.controls_locked = true;
    a11y::install_slot_hotkey(&fake_slot_hotkey);
    calls = g_touch_frame_calls;
    run_frame(&tap, 1);
    check("a corner tap during a script lock does not open the sheet",
          !has(status_json(), "\"state_menu\":true"));
    check("the script-lock tap reaches the game", g_touch_frame_calls == calls + 1);

    overworld_scene(true);   // a message box is waiting for A
    calls = g_touch_frame_calls;
    run_frame(&tap, 1);
    check("a corner tap during dialogue advances text instead of opening the sheet",
          !has(status_json(), "\"state_menu\":true"));
    check("the dialogue tap reaches the game", g_touch_frame_calls == calls + 1);
}

// The Options screen is not an sMenu. Its rows live in the option_menu task
// while it is open and SaveBlock2 is written only on exit, so reading only
// SaveBlock2 answers stale values, and the old code answered just "Options."
// at any point. The live task values are what the player is looking at.
static void test_options() {
    reset_guest();
    const std::uint32_t task = addr::gTasks + 1 * emerald::guest::off::kTaskSize;
    w32(task + 0, 0x080BA86C);   // Task_OptionMenuProcessInput
    w8(task + emerald::guest::off::kTaskActive, 1);
    const std::uint32_t d = task + emerald::guest::off::kTaskData;
    w16(d + 0 * 2, 1);   // selection: BATTLE SCENE
    w16(d + 1 * 2, 2);   // text speed: FAST
    w16(d + 2 * 2, 1);   // battle scene: OFF
    w16(d + 3 * 2, 1);   // battle style: SET
    w16(d + 4 * 2, 1);   // sound: STEREO
    w16(d + 5 * 2, 2);   // button mode: L=A
    w16(d + 6 * 2, 4);   // frame type 5
    std::string line = read_line(emerald::touch::SceneKind::Options);
    std::printf("options (live): %s\n", line.c_str());
    check("the Options readout names the text speed", has(line, "Text speed FAST"));
    check("the Options readout names the battle scene", has(line, "Battle scene OFF"));
    check("the Options readout names the battle style", has(line, "Battle style SET"));
    check("the Options readout names the sound mode", has(line, "Sound STEREO"));
    check("the Options readout names the button mode", has(line, "Button mode L equals A"));
    check("the Options readout names the frame type", has(line, "Frame type 5"));
    check("the Options readout names the selected row", has(line, "Selected: BATTLE SCENE"));

    w16(d + 1 * 2, 0);   // left/right changed text speed to SLOW
    line = read_line(emerald::touch::SceneKind::Options);
    check("an Options change is reflected before the screen is saved",
          has(line, "Text speed SLOW") && !has(line, "Text speed FAST"));

    // After the task is gone (screen closing) the committed SaveBlock2 values
    // are the fallback. Bits: text 1, frame 2, sound 1, style 0.
    w8(task + emerald::guest::off::kTaskActive, 0);
    const std::uint32_t sb2 = 0x0201F000;
    w32(addr::gSaveBlock2Ptr, sb2);
    w8(sb2 + 0x13, 1);   // button mode LR
    w16(sb2 + 0x14, static_cast<unsigned>(1 | (2 << 3) | (1 << 8)));
    line = read_line(emerald::touch::SceneKind::Options);
    check("with no live task the Options readout falls back to the saved values",
          has(line, "Text speed MID") && has(line, "Sound STEREO") &&
              has(line, "Frame type 3") && has(line, "Button mode LR"));
}

// The trainer card's values are not printed as one string; they are drawn as
// digits and icons. The read key answered only "Trainer card." before this.
static void test_trainer_card() {
    reset_guest();
    const std::uint32_t sb2 = 0x0201F000;
    const std::uint32_t sb1 = 0x0201E000;
    w32(addr::gSaveBlock2Ptr, sb2);
    w32(addr::gSaveBlock1Ptr, sb1);
    name_at(sb2, "B", 8);
    w16(sb2 + 0x0A, 12345);
    w16(sb2 + 0x0E, 1);    // play time hours
    w8(sb2 + 0x10, 40);    // minutes
    w32(sb1 + 0x490, 2800);
    for (int i = 0; i < 5; ++i) {
        const int flag = 0x867 + i;
        const std::uint32_t at = sb1 + 0x1270 + static_cast<std::uint32_t>(flag / 8);
        w8(at, r8(at) | (1u << (flag & 7)));
    }
    const std::string line = read_line(emerald::touch::SceneKind::TrainerCard);
    std::printf("trainer card: %s\n", line.c_str());
    check("the trainer card readout names the player", has(line, "B, ID 12345"));
    check("the trainer card readout names the money", has(line, "2800 yen"));
    check("the trainer card readout names the play time", has(line, "1 hour 40 minutes"));
    check("the trainer card readout names the badge count", has(line, "5 badges"));
}

// The summary screen's data is a heap struct reached through sMonSummaryScreen,
// and its page cursor lives there rather than in SaveBlock2. The old read key
// answered a bare "Summary." on every page.
static void test_summary() {
    reset_guest();
    const std::uint32_t ptr = 0x02038000;
    const std::uint32_t sum = ptr + 0x70;
    w32(addr::SummaryScreenData, ptr);
    name_at(ptr + 0x0C + 0x08, "TORCHIC", 10);
    w16(sum + 0x00, 255);   // species: Torchic
    w8(sum + 0x04, 0);      // not an egg
    w8(sum + 0x05, 5);      // level
    w16(sum + 0x20, 20);    // current HP
    w16(sum + 0x22, 20);    // max HP
    w16(sum + 0x24, 10);    // attack
    w16(sum + 0x26, 9);     // defense
    w16(sum + 0x28, 11);    // special attack
    w16(sum + 0x2A, 10);    // special defense
    w16(sum + 0x2C, 12);    // speed
    w16(sum + 0x14, 33);    // move 1: Tackle
    w8(sum + 0x1C, 15);     // move 1 PP
    name_at(addr::gMoveNames + 33 * 13, "TACKLE", 13);
    w8(ptr + 0x40C0, 0);    // PSS_PAGE_INFO

    std::string line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (info): %s\n", line.c_str());
    check("the summary readout names the info page", has(line, "Info page"));
    check("the summary readout names the Pokémon", has(line, "TORCHIC"));
    check("the summary readout names level and HP",
          has(line, "level 5") && has(line, "HP 20 out of 20"));

    w8(ptr + 0x40C0, 1);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (skills): %s\n", line.c_str());
    check("changing to the skills page changes the summary readout",
          has(line, "Skills page"));
    check("the skills page reads the copied stats",
          has(line, "Attack 10") && has(line, "defense 9") &&
              has(line, "speed 12"));

    w8(ptr + 0x40C0, 2);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (battle moves): %s\n", line.c_str());
    check("the battle-moves page names the move",
          has(line, "Battle Moves page") && has(line, "TACKLE"));
    check("the battle-moves page names the PP", has(line, "15 PP"));

    w8(ptr + 0x40C0, 3);
    line = read_line(emerald::touch::SceneKind::Summary);
    check("the contest-moves page is named", has(line, "Contest Moves page"));

    // An egg's summary has only the info page.
    name_at(ptr + 0x0C + 0x08, "EGG", 10);
    w8(sum + 0x04, 1);
    w8(ptr + 0x40C0, 2);
    line = read_line(emerald::touch::SceneKind::Summary);
    check("an egg summary says it is an egg, not a page",
          has(line, "EGG") && has(line, "egg") && !has(line, "Battle Moves"));

    // No live screen: fall back to the last viewed party member.
    w32(addr::SummaryScreenData, 0);
    w8(addr::SummaryLastViewedMon, 0);
    w8(addr::gPlayerPartyCount, 1);
    const std::uint32_t mon = addr::gPlayerParty;
    name_at(mon + 0x08, "MUDKIP", 10);
    w8(mon + 0x54, 7);
    w16(mon + 0x56, 24);
    w16(mon + 0x58, 24);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (fallback): %s\n", line.c_str());
    check("without a live screen the summary falls back to the party",
          has(line, "Info page") && has(line, "MUDKIP") && has(line, "level 7"));
}

// The summary's info page and its fourth (contest) page draw values that are
// not text: the held item and the contest category/appeal/jam hearts. The old
// readout omitted the item and answered the contest page with the battle-move
// list, so a player could not hear either. These are the fields the screen
// actually shows, read from PokeSummary (+0x2E item, +0x14 moves) and the
// game's ContestMove/ContestEffect tables.
static void test_summary_extra() {
    reset_guest();
    const std::uint32_t ptr = 0x02038000;
    const std::uint32_t sum = ptr + 0x70;
    w32(addr::SummaryScreenData, ptr);
    name_at(ptr + 0x0C + 0x08, "TORCHIC", 10);
    w16(sum + 0x00, 255);
    w8(sum + 0x04, 0);
    w8(sum + 0x05, 5);
    w16(sum + 0x20, 20);
    w16(sum + 0x22, 20);
    w16(sum + 0x2E, 13);              // held item: POTION
    name_at(addr::gItems + 13 * 0x2C, "POTION", 14);
    w16(sum + 0x14, 33);              // TACKLE
    w16(sum + 0x16, 45);              // GROWL
    w8(sum + 0x1C, 15);
    name_at(addr::gMoveNames + 33 * 13, "TACKLE", 13);
    name_at(addr::gMoveNames + 45 * 13, "GROWL", 13);
    w8(ptr + 0x40C0, 0);              // info page
    std::string line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (held item): %s\n", line.c_str());
    check("the info page names the held item", has(line, "Holding POTION"));

    // The item table ends at gItems + 377 * 0x2C. A corrupted id must fall
    // back to a number, not decode the next ROM table as an item name.
    w16(sum + 0x2E, 400);
    name_at(addr::gItems + 400 * 0x2C, "GARBAGE", 14);
    w8(ptr + 0x40C0, 0);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (invalid item): %s\n", line.c_str());
    check("an out-of-range held item is named by number",
          has(line, "Holding item 400") && !has(line, "GARBAGE"));
    w16(sum + 0x2E, 13);

    // A summary with no nickname falls back to gSpeciesNames. That table has
    // 412 entries; an invalid id must not decode the next ROM table.
    name_at(ptr + 0x0C + 0x08, "", 10);
    w16(sum + 0x00, 500);
    name_at(addr::gSpeciesNames + 500 * 11, "GARBAGE", 11);
    w8(ptr + 0x40C0, 0);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (invalid species): %s\n", line.c_str());
    check("an out-of-range species does not decode the next table",
          !has(line, "GARBAGE") && has(line, "Pokémon"));
    name_at(ptr + 0x0C + 0x08, "TORCHIC", 10);
    w16(sum + 0x00, 255);

    // gMoveNames has 355 entries. An invalid id used to bypass move_name() and
    // decode gMoveNames + id * 13, which is the next table once past the end.
    w16(sum + 0x14, 355);
    w16(sum + 0x16, 0);
    name_at(addr::gMoveNames + 355 * 13, "GARBAGE", 13);
    w8(ptr + 0x40C0, 2);
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (invalid move): %s\n", line.c_str());
    check("an out-of-range move id is named by number",
          has(line, "Move 1: Move 355") && !has(line, "GARBAGE"));
    w16(sum + 0x14, 33);
    w16(sum + 0x16, 45);

    // ContestMove[33] = effect 1, category COOL; ContestMove[45] = effect 2,
    // category BEAUTY. ContestEffect[1] = appeal 2/jam 1, [2] = 1/3.
    w8(addr::gContestMoves + 33 * 8, 1);
    w8(addr::gContestMoves + 33 * 8 + 1, 0);
    w8(addr::gContestMoves + 45 * 8, 2);
    w8(addr::gContestMoves + 45 * 8 + 1, 1);
    w8(addr::gContestEffects + 1 * 3 + 1, 2);
    w8(addr::gContestEffects + 1 * 3 + 2, 1);
    w8(addr::gContestEffects + 2 * 3 + 1, 1);
    w8(addr::gContestEffects + 2 * 3 + 2, 3);
    name_at(0x08300000, "COOL", 12);
    name_at(0x08300010, "BEAUTY", 12);
    w32(addr::gContestMoveTypeTextPointers + 0, 0x08300000);
    w32(addr::gContestMoveTypeTextPointers + 4, 0x08300010);
    w8(ptr + 0x40C0, 3);              // contest moves page
    line = read_line(emerald::touch::SceneKind::Summary);
    std::printf("summary (contest): %s\n", line.c_str());
    check("the contest page names the category", has(line, "TACKLE, COOL"));
    check("the contest page names appeal and jam",
          has(line, "appeal 2, jam 1") && has(line, "appeal 1, jam 3"));
    check("the contest page does not reuse the battle PP line",
          !has(line, "15 PP"));
}

// Pokédex counters are sprite digits, and the Hoenn view counts in Hoenn order
// rather than national order. The read key used to say only "Pokédex.", so a
// player could not hear the two numbers the screen exists to show.
static void test_pokedex() {
    reset_guest();
    const std::uint32_t sb2 = 0x0201F000;
    w32(addr::gSaveBlock2Ptr, sb2);
    const std::uint32_t dex = sb2 + 0x18;
    w8(dex + 1, 0);          // DEX_MODE_HOENN
    w8(dex + 2, 0xDA);       // national mode is legal, but not selected
    auto set = [&](std::uint32_t base, int national) {
        const int n = national - 1;
        const std::uint32_t at = base + static_cast<std::uint32_t>(n / 8);
        w8(at, r8(at) | (1u << (n & 7)));
    };
    set(dex + 0x10, 252);    // Treecko, in the Hoenn Dex
    set(dex + 0x44, 252);
    set(dex + 0x44, 255);    // Torchic, seen only
    set(dex + 0x10, 1);      // Bulbasaur, not in the Hoenn Dex
    set(dex + 0x44, 1);
    std::string line = read_line(emerald::touch::SceneKind::Pokedex);
    std::printf("pokedex (Hoenn): %s\n", line.c_str());
    check("the Hoenn Pokédex readout names the view", has(line, "Hoenn mode"));
    check("the Hoenn count ignores non-Hoenn species",
          has(line, "2 seen, 1 caught"));

    w8(dex + 1, 1);          // DEX_MODE_NATIONAL
    line = read_line(emerald::touch::SceneKind::Pokedex);
    std::printf("pokedex (National): %s\n", line.c_str());
    check("the National Pokédex readout names the view", has(line, "National mode"));
    check("the National count includes every national bit",
          has(line, "3 seen, 2 caught"));
}

// An egg has no HP, and party_field_speech skipped every slot with max HP 0.
// A party carrying an egg therefore read as if the egg were not in it.
static void test_party_egg() {
    reset_guest();
    w8(addr::gPlayerPartyCount, 2);
    const std::uint32_t mon0 = addr::gPlayerParty;
    name_at(mon0 + 0x08, "TORCHIC", 10);
    w8(mon0 + 0x54, 5);
    w16(mon0 + 0x56, 20);
    w16(mon0 + 0x58, 20);
    const std::uint32_t mon1 = addr::gPlayerParty + 0x64;
    name_at(mon1 + 0x08, "EGG", 10);
    w8(mon1 + 0x54, 0);
    w16(mon1 + 0x56, 0);
    w16(mon1 + 0x58, 0);
    const std::string line = read_line(emerald::touch::SceneKind::Party);
    std::printf("party with egg: %s\n", line.c_str());
    check("the party readout keeps the ordinary member", has(line, "TORCHIC"));
    check("the party readout includes the egg", has(line, "EGG"));
}

// SELECT on the battle move list enters HandleMoveSwitching: the highlighted
// move is swapped with the slot under a second cursor. The old line said
// "Choose a move to forget." - the one screen where a reorder is mistaken for a
// deletion - and the destination slot was never spoken. The two cursors live in
// gMoveSelectionCursor and gMultiUsePlayerCursor.
static void test_move_switch() {
    reset_guest();
    const std::uint32_t mon = emerald::guest::addr::gBattleMons;   // battler 0
    w16(mon + 0x0C, 10);   // SCRATCH
    w16(mon + 0x0E, 45);   // GROWL
    w16(mon + 0x10, 52);   // EMBER
    w16(mon + 0x12, 98);   // QUICK ATTACK
    w8(mon + 0x24, 35);
    w8(mon + 0x25, 40);
    w8(mon + 0x26, 25);
    w8(mon + 0x27, 30);
    name_at(mon + 0x30, "TORCHIC", 11);
    w8(emerald::guest::addr::gBattlersCount, 2);
    emerald::touch::Core& c = emerald::touch::core();
    c.scene = emerald::touch::SceneState{};
    c.scene.kind = emerald::touch::SceneKind::Battle;
    c.scene.battle.active = true;
    c.scene.battle.control = emerald::touch::BattleControl::MoveSwitch;
    c.scene.battle.battler = 0;
    c.scene.battle.moves = 4;
    c.scene.battle.move_cursor = 0;    // the move being moved (SCRATCH)
    c.scene.battle.target_cursor = 2;  // the slot it will swap with (EMBER)
    g_said.clear();
    a11y::push_action(a11y::Action::ReadStatus);
    run_frame(nullptr, 0);
    std::string line;
    bool mentioned_forget = false;
    for (const std::string& s : g_said) {
        if (s.find("Swap with slot 3 of 4") != std::string::npos) line = s;
        if (has(s, "forget")) mentioned_forget = true;
    }
    std::printf("move switch: %s\n", line.c_str());
    check("the move-reorder screen names the destination slot", !line.empty());
    check("the move-reorder screen does not claim the move is being forgotten",
          !mentioned_forget);
    check("the readout tracks the destination cursor, not -9999",
          has(status_json(), "\"selected\":2"));
}

// A state load replaces the machine behind every cache. `g_message` still held
// the page that was on screen before the load, so `poll_message_text`'s
// `text == g_message` guard suppressed the same page in the restored state; a
// menu that reused its window id was treated as still open; and a cue that had
// just played suppressed the same cue on the newly loaded map.
static void test_restore() {
    reset_guest();
    overworld_scene(false);
    name_at(addr::gStringVar4, "HELLO", 40);
    w8(addr::sFieldMessageBoxMode, 1);
    run_frame(nullptr, 0);
    const std::string before = status_json();
    std::printf("restore (before): %s\n", before.c_str());
    check("the visible message box is spoken before the load",
          has(before, "\"message\":\"HELLO\""));

    // The restored slot has no message box and no string. The old layer kept
    // the pre-load line; the fixed layer re-reads the restored printers.
    w8(addr::sFieldMessageBoxMode, 0);
    name_at(addr::gStringVar4, "", 40);
    ++g_runtime_state_epoch;
    overworld_scene(false);
    run_frame(nullptr, 0);
    const std::string after = status_json();
    std::printf("restore (after): %s\n", after.c_str());
    check("a restore drops the old screen's spoken message",
          has(after, "\"message\":\"\""));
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

// ── Test 3: a missing touch frame stops at the spoken layer ──────────────
//
// emerald_a11y.cpp is installed as the engine's input_frame callback. Its
// guard for a null frame used to forward the null to touch::input_frame,
// whose first line is `c.frame = f->frame_count` — a crash, not a return.
// The stub above records that hand-off, so this fails on the pre-fix source
// even though it cannot reproduce the dereference itself.
static void test_null_frame() {
    const int calls = g_touch_frame_calls;
    const int nulls = g_touch_null_frames;
    const std::uint16_t keys = a11y::input_frame(nullptr);
    check("a null frame returns no keys", keys == 0);
    check("a null frame is not handed to the touch layer",
          g_touch_frame_calls == calls && g_touch_null_frames == nulls);
}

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

// A long line is cut to the speech limit, but the cut must not split a UTF-8
// character. The old byte-count resize left a dangling lead byte whenever the
// boundary fell inside a multibyte character, which Android TTS renders as a
// replacement glyph or a dropped word.
static bool valid_utf8(const std::string& s) {
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t n = 0;
        if (c < 0x80) n = 1;
        else if ((c & 0xE0) == 0xC0) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if ((c & 0xF8) == 0xF0) n = 4;
        else return false;
        if (i + n > s.size()) return false;
        for (std::size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

static void test_long_text_utf8() {
    std::string text(999, 'a');
    text += "\xC3\xA9";   // 1001 bytes: the 1000-byte cut would split the é
    g_said.clear();
    a11y::speak_now(text.c_str(), true, true);
    check("a long line is still spoken once", g_said.size() == 1);
    if (g_said.empty()) return;
    const std::string& said = g_said.front();
    check("the long line stays within the speech limit", said.size() <= 1000);
    check("truncation does not leave a dangling UTF-8 lead byte", valid_utf8(said));
    check("truncation keeps the complete prefix", said.size() == 999);
}

// Battle narration is expanded into gDisplayedStringBattle before
// BattlePutTextOnWindow calls AddTextPrinter. The entry hook catches that call,
// but the polling backstop (used when the hook is disabled or the printer is
// reached through another path) read gStringVar4, which still held the last
// field sentence. The result was stale overworld speech in a battle, or no
// speech at all when the field buffer was empty. This drives the real
// input_frame with a live battle message printer and both buffers populated.
static void test_battle_fallback() {
    reset_guest();
    emerald::touch::Core& c = emerald::touch::core();
    c.scene = emerald::touch::SceneState{};
    c.scene.kind = emerald::touch::SceneKind::Battle;
    c.scene.battle.active = true;
    name_at(addr::gStringVar4, "FIELD TEXT", 20);
    name_at(addr::gDisplayedStringBattle, "TACKLE USED", 20);
    // Message printer (window 0) is still typing; no menu or list is live.
    w8(addr::sTextPrinters + 0x1B, 1);
    w8(addr::sTextPrinters + 0x04, 0);
    g_said.clear();
    run_frame(nullptr, 0);
    bool spoke_battle = false, spoke_field = false;
    for (const std::string& s : g_said) {
        if (has(s, "TACKLE USED")) spoke_battle = true;
        if (has(s, "FIELD TEXT")) spoke_field = true;
    }
    std::printf("battle fallback: battle=%d field=%d\n", spoke_battle, spoke_field);
    check("battle polling fallback speaks the battle message", spoke_battle);
    check("battle polling fallback does not speak the stale field buffer", !spoke_field);
}

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    a11y::install_sink(&capture, nullptr, nullptr);
    a11y::enable(true);
    if (mode == "read") {
        test_read();
    } else if (mode == "bounds") {
        test_bounds();
    } else if (mode == "null") {
        test_null_frame();
    } else if (mode == "sheet") {
        test_sheet();
    } else if (mode == "restore") {
        test_restore();
    } else if (mode == "move_switch") {
        test_move_switch();
    } else if (mode == "options") {
        test_options();
    } else if (mode == "trainer_card") {
        test_trainer_card();
    } else if (mode == "party_egg") {
        test_party_egg();
    } else if (mode == "pokedex") {
        test_pokedex();
    } else if (mode == "summary") {
        test_summary();
    } else if (mode == "summary_extra") {
        test_summary_extra();
    } else if (mode == "battle_fallback") {
        test_battle_fallback();
    } else if (mode == "long_text") {
        test_long_text_utf8();
    } else {
        std::printf(
            "usage: %s read|bounds|null|sheet|restore|move_switch|options|trainer_card|party_egg|pokedex|summary|summary_extra|battle_fallback|long_text\n",
            argv[0]);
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
