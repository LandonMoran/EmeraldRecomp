// emerald_a11y.cpp — spoken UI for Pokémon Emerald. See emerald_a11y.h.
//
// Everything here reads guest state through emerald::guest::Mem (bounds-checked,
// read-only) and steers the game only with synthesized key presses, exactly
// like the touch policy. Speech content comes from three sources:
//
//   1. The text printer. AddTextPrinter (0x0800467C) receives a stack-built
//      TextPrinterTemplate whose first field is the string the game is about to
//      draw. Hooking its entry captures dialogue, battle messages, map-name
//      banners and menu labels as the game itself spells them, before the
//      typewriter animation advances. Field messages and battle messages do not
//      go through AddTextPrinterParameterized, so the template entry point is
//      the only hook that sees all of them.
//   2. ListMenu item name pointers (task data + 0x08), which give real item
//      names for the bag, shops and PC lists.
//   3. Battle state: action/move/target cursors, move names, types and PP.

#include "emerald_a11y.h"

#include "emerald_text_filter.h"  // readouts (health box) vs speech
#include "emerald_cues.h"    // audio cues + interaction outcomes
#include "emerald_hotkeys.h"  // pad commands, chord decoding
#include "emerald_nav.h"     // exits, stairs, adjacent people/items
#include "emerald_puzzle.h"  // terrain, room changes, forced moves
#include "dev/emerald_devtools.h"  // dev-only warp service (compiled out normally)
#include "emerald_settings.h"  // pad-editable spoken settings

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "touch/emerald_guest.h"
#include "mini_json.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"        // the same mod state the Mods menu edits
#include "runtime_arm.h"
#if __has_include("recomp_launcher.h")
#include "recomp_launcher.h"    // RecompLauncherCModProvider (feature_set_option)
#define EMERALD_HAS_MOD_PROVIDER 1
#else
#define EMERALD_HAS_MOD_PROVIDER 0
#endif
#include "touch/emerald_touch.h"
#include "emerald_state_slots.h"
#include "emerald_text_decode.h"
#include "runtime_bus_bridge.h"   // g_runtime_state_epoch (bumped on restore)

#include <filesystem>
#include <system_error>

namespace emerald::accessibility {

namespace {

namespace k = gbarecomp;
namespace guest = emerald::guest;
using guest::Mem;
using emerald::touch::BattleControl;
using emerald::touch::Core;
using emerald::touch::ListState;
using emerald::touch::MenuState;
using emerald::touch::SceneKind;
using emerald::touch::SceneState;
using emerald::touch::scene_name;
namespace addr = emerald::guest::addr;
namespace off = emerald::guest::off;
namespace fn = emerald::guest::fn;

constexpr int kMaxItems = 32;
// One printed page of Emerald text is up to ~600 characters (Birch's world
// speech is 431). Cutting at 400 stopped a sentence mid-word ("…I've been"),
// so the cap sits above a full page; Android's TTS takes 4000 per utterance.
constexpr int kMaxText = 1000;

const char* scene_speech_name(SceneKind kind);   // defined below

// ── Speech sink ──────────────────────────────────────────────────────────

SpeakFn g_speak_fn = nullptr;
void (*g_stop_fn)() = nullptr;
void (*g_rate_fn)(float) = nullptr;

bool g_enabled = false;
bool g_speak_text = true;
int g_verbosity = 1;   // 0 = menus/battle/screens, 1 = all printed text
float g_rate = 1.0f;

std::uint64_t g_frame = 0;
std::string g_last_spoken;
std::uint64_t g_last_said_frame = 0;
std::string g_message;          // latest spoken game text (for repeat/status)
// The party box is drawn in pieces - "20" then "/", then the max HP - and the
// current-HP piece is repainted once per step of the bar while HP animates. A
// line built from it is held here until the number stops moving, so a potion
// says the result once instead of once per frame.
std::string g_party_pending;
std::uint64_t g_party_pending_at = 0;
bool g_kind_announced = false;   // the current screen has said its name

// ── Diagnostic log (TCP) ─────────────────────────────────────────────────

struct LogEntry {
    std::uint64_t frame = 0;
    std::uint64_t seq = 0;      // monotonic: the ring trims, the numbering does not
    std::string text;
    int interrupt = 0;
};
std::mutex g_log_m;
std::deque<LogEntry> g_log;
std::uint64_t g_log_seq = 0;
constexpr std::size_t kLogSize = 64;

// ── Text captured from AddTextPrinter ────────────────────────────────────

struct PrintEvent {
    std::uint32_t window = 0xFF;
    std::uint32_t y = 0;
    std::uint64_t frame = 0;
    std::string text;                  // whole string, lines joined by '\n'
    std::vector<std::string> lines;    // one entry per printed line
};
std::vector<PrintEvent> g_prints;
// Diagnostics: proves whether the printer hook is being entered at all, which
// is the difference between "the game is silent" and "the hook is dead".
std::uint64_t g_prints_seen = 0;
std::uint64_t g_last_print_frame = 0;   // when the printer hook last saw a print
std::string g_last_print;
// Every key bit the mod handed the game since the last status read. The pad
// needs this to tell "the game ignored me" from "the tap never arrived", which
// is exactly the difference that stalled the first tree and the Trick House
// dolls.

// Labels drawn into a menu window, in draw order. The game prints its own
// option strings (including the player's name in the Start menu), so this is
// the label list without guessing anything.
//
// A menu prints its entries on the frame it opens; the classifier only calls it
// a menu a frame or two later, which is a surface change, and the surface change
// used to drop exactly those labels. So two generations are kept: the one being
// filled and the one that arrived just before, matched back by window id. That
// is what makes the Start menu audible - every door to the party, the bag and
// saving goes through it.
struct LabelSet {
    std::uint8_t window = 0xFF;
    std::vector<std::string> labels;
};
LabelSet g_labels;
LabelSet g_labels_prev;

// ── Watched state ────────────────────────────────────────────────────────

SceneKind g_kind = SceneKind::Unknown;
bool g_had_scene = false;
bool g_surface_changed = false;
std::uint32_t g_surface = 0;

bool g_menu_live = false;
// The row a menu last announced. A prompt that redraws itself (a YES/NO box
// keeps its frame after every press) re-ran the open branch and repeated the
// same row: "YES." five times while the player pressed A on one question. The
// question is spoken once; after that only a real change speaks.
std::string g_menu_said;
std::uint64_t g_menu_said_frame = 0;
// A prompt redrawn by the game closes and reopens its menu around every press,
// so the row was re-announced each time ("YES." six times on one question).
// The same text is repeated only after this long, and a scene change forgets it.
constexpr std::uint64_t kMenuRepeatFrames = 400;
// The question the row answers. A prompt redrawn around every press keeps both
// the same; the timeout above still lets a genuinely reopened menu repeat it.
std::string g_menu_question;
bool g_battle_seen = false;   // a battle is running (for the trainer cue)
int g_battle_retry = 0;       // frames left to retry a refused trainer cue
// A list that re-reports its open row a frame or two later (the row, then its
// description, then the row again) said the same row twice. Opening is one
// event; a second "open" inside kListQuietFrames is the same one.
std::uint64_t g_list_opened_frame = 0;
constexpr std::uint64_t kListQuietFrames = 20;
// The row just announced. A row the layer says twice inside kRowQuietFrames is
// one announcement that took two routes (the open branch and the deferred
// retry, or the open and a one-frame surface change), not two moves: the cursor
// cannot land on the same row twice that fast.
std::string g_row_text;
std::uint64_t g_row_frame = 0;
constexpr std::uint64_t kRowQuietFrames = 20;

bool row_already_said(const std::string& text) {
    return text == g_row_text && g_frame - g_row_frame < kRowQuietFrames;
}

bool menu_row_is_new(const std::string& text) {
    return text != g_menu_said || g_message != g_menu_question ||
           g_frame - g_menu_said_frame >= kMenuRepeatFrames;
}

void note_row_said(const std::string& text) {
    g_row_text = text;
    g_row_frame = g_frame;
}
// The Mart's last question ("POTION? Certainly. How many would you like?"), for
// the read key while its count box is up: the count itself is not the question.
std::string g_shop_question;
std::uint8_t g_menu_window = 0xFF;
int g_menu_cursor = -9999;

bool g_list_live = false;
std::uint8_t g_list_task = 0xFF;
int g_list_index = -9999;

BattleControl g_control = BattleControl::None;
int g_battle_cursor = -9999;

// Name entry keyboard state (page, cursor, typed name).
bool g_naming_live = false;
int g_naming_page = -1;
int g_naming_row = -9999;
int g_naming_column = -9999;
bool g_naming_button = false;
std::string g_naming_typed;

bool g_pending_item = false;
int g_bag_row = -1;   // (pocket << 16) | cursor, to hear every move in the bag
// (box << 16) | (area << 8) | slot, so the PC box grid says the slot under the
// cursor. The storage system keeps its cursor in file-static variables, but
// their addresses are imported data symbols, so they can be read like any other
// global.
constexpr std::uint32_t kStoragePtr = 0x03005D94;        // gPokemonStoragePtr
constexpr std::uint32_t kStorageCursorArea = 0x02039D78;  // sCursorArea
constexpr std::uint32_t kStorageCursorPos = 0x02039D79;   // sCursorPosition
constexpr std::uint32_t kStorageBoxes = 0x0004;           // struct PokemonStorage::boxes
constexpr std::uint32_t kStorageBoxNames = 0x8344;        // struct PokemonStorage::boxNames
constexpr std::uint32_t kBoxMonSize = 0x50;
constexpr int kBoxSlots = 30;
int g_storage_row = -1;
int g_pending_deadline = 0;

// ── Navigation ("select this item") ─────────────────────────────────────

struct Nav {
    bool active = false;
    int target = 0;
    std::uint32_t surface = 0;
    int last = -9999;
    int stuck = 0;
} g_nav;

// ── Action queue (UI thread / TCP → emulation thread) ────────────────────

std::mutex g_action_m;
struct QueuedAction {
    int action = 0;
    int arg = 0;
    std::uint64_t frame = 0;   // guest frame when the press was queued
    std::uint64_t tick = 0;    // frames the layer has *processed* at that point
};
// Frames processed since the layer started. The guest frame counter is not a
// clock: it jumps when a state is loaded and in the test fixtures, and an action
// queued at frame 0 then looked 500 frames old to the staleness rule below and
// was thrown away - which is why the first read after a jump was silent.
std::uint64_t g_tick = 0;
std::deque<QueuedAction> g_actions;

// ── Text decoding ────────────────────────────────────────────────────────

void trim(std::string* s) {
    std::size_t begin = 0, end = s->size();
    while (begin < end && ((*s)[begin] == ' ' || (*s)[begin] == '\n')) ++begin;
    while (end > begin && ((*s)[end - 1] == ' ' || (*s)[end - 1] == '\n')) --end;
    if (begin == 0 && end == s->size()) return;
    *s = s->substr(begin, end - begin);
}

// Gen III charmap → UTF-8, read one byte at a time through the bounds-checked
// bus view. The table, the control-code lengths and the symbol coverage live in
// emerald_text_decode.h so a unit test can decode a literal string without an
// emulator; this wrapper only supplies the bus.
std::string decode(const Mem& m, std::uint32_t address, std::size_t max_len,
                   bool keep_line_breaks = false) {
    if (!address) return std::string();
    return decode_charmap(
        [&m, address](std::size_t i) {
            return m.u8(address + static_cast<std::uint32_t>(i));
        },
        max_len, keep_line_breaks);
}

// ── Speech ───────────────────────────────────────────────────────────────

void log_line(const std::string& text, int interrupt) {
    std::lock_guard<std::mutex> lk(g_log_m);
    g_log.push_back({g_frame, ++g_log_seq, text, interrupt});
    while (g_log.size() > kLogSize) g_log.pop_front();
}

// allow_repeat: say it even if these exact words were the last thing said. The
// default drops an identical sentence repeated inside 90 frames so a line that
// is refreshed every frame does not stutter; a caller passing true is saying
// the fact has just become true again (you walked back up to the ledge, you fell
// in the same pit twice) and the repeat is the point.
void say(std::string text, bool interrupt, bool allow_repeat = false) {
    std::string out;
    bool space = false;
    for (char ch : text) {
        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
        if (ch == ' ') {
            if (!space && !out.empty()) out += ' ';
            space = true;
            continue;
        }
        space = false;
        out += ch;
    }
    trim(&out);
    if (out.empty()) return;
    if (out.size() > kMaxText) {
        // Cut at a UTF-8 character boundary. Byte-count truncation can land in
        // the middle of a multibyte character ("é" is two bytes, the emoji
        // block four); handing the dangling lead byte to Android TTS produces
        // a replacement character or a dropped word. Move back over the
        // continuation bytes to the start of the character at the cut, then
        // exclude it as a whole. If the cut lands exactly on a lead byte,
        // the while loop stops there but the character is incomplete - back up
        // one more byte to exclude the dangling lead byte.
        std::size_t cut = kMaxText;
        while (cut > 0 &&
               (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80)
            --cut;
        if (cut < out.size() &&
            (static_cast<unsigned char>(out[cut]) & 0xC0) >= 0xC0) {
            // Landed on a lead byte: the character is incomplete, drop it.
            --cut;
        }
        out.resize(cut);
        const std::size_t stop = out.find_last_of(".!?");
        if (stop != std::string::npos && stop > out.size() / 2)
            out.resize(stop + 1);      // end on a sentence, not inside a word
    }
    // An identical line inside a dozen frames is the same fact twice, and the
    // interrupt flag does not make it a new fact. It used to: navigation always
    // interrupts, so a list that re-reported its open row two frames later spoke
    // the row a second time over itself. Interrupting still cuts off a different
    // sentence; only an exact repeat inside the window is dropped here.
    if (!allow_repeat && out == g_last_spoken && g_frame - g_last_said_frame < 12)
        return;
    if (!interrupt && !allow_repeat && out == g_last_spoken &&
        g_frame - g_last_said_frame < 90)
        return;
    g_last_spoken = out;
    g_last_said_frame = g_frame;
    log_line(out, interrupt ? 1 : 0);
    if (g_speak_fn) {
        g_speak_fn(out.c_str(), interrupt ? 1 : 0);
    } else {
        std::fprintf(stderr, "[emerald:a11y] speak%s: %s\n", interrupt ? "!" : "",
                     out.c_str());
    }
}

// ── Save states (spoken) ─────────────────────────────────────────────────
//
// The runtime owns save states: the menu rows and the F1..F9 / Shift+F1..F9
// hotkeys both end in one host event (HostWindow::Events::save_slot/
// load_slot), and a game cannot call its snapshot code. So the layer types the
// slot hotkey the host already understands and then reads the file the engine
// wrote (emerald_state_slots.h mirrors the engine's own slot path). The visual
// menu keeps working exactly as it did; this is a second, spoken way in.
//
// A host event queue exists only while the game window runs, which is every
// real session (pad, touch and the menu all arrive through it). Without one the
// layer says save states are unavailable rather than claiming a save happened.

SlotHotkeyFn g_slot_hotkey = nullptr;
LaunchPaths g_paths;          // where this run's slots live (--state-dir / ROM)
int g_state_slot = 1;         // the slot the spoken path uses, 1..9
bool g_state_menu = false;    // the spoken save/load sheet is open

// How long a save or load may take before the layer reports it as failed. The
// engine performs both synchronously at the next present boundary.
constexpr std::uint64_t kStateOpFrames = 120;
// Corner-tap zone: the top-left fifth of the game image. A tap there walks the
// player into the map's corner, which is why it is free to mean "save states".
constexpr float kStateCornerFraction = 0.2f;

struct StateOp {
    bool active = false;
    bool save = false;
    int slot = 0;
    std::uint64_t deadline = 0;
    unsigned long long epoch = 0;  // g_runtime_state_epoch at the request
    std::string path;              // the file this slot names (empty when unknown)
    std::string before;            // its stamp when the request was made
} g_state_op;

// "<mtime>:<size>", or empty when the file is not there. Only a change between
// two reads matters, so the absolute value is not interesting.
std::string slot_stamp(const std::string& path) {
    if (path.empty()) return std::string();
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    if (ec) return std::string();
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return std::string();
    return std::to_string(
               static_cast<long long>(stamp.time_since_epoch().count())) +
           ":" + std::to_string(static_cast<unsigned long long>(size));
}

void close_state_menu(const char* speech) {
    if (!g_state_menu) return;
    g_state_menu = false;
    if (speech && *speech) say(speech, true);
}

bool open_state_menu() {
    // The sheet can only do anything through the host event sink. Offering its
    // five gestures first and answering "save states need the game window"
    // after the player taps Save is a promise the session cannot keep (desktop
    // touch, or Android before the bridge attaches). Say so up front instead.
    if (!g_slot_hotkey) {
        say(slot_unavailable_speech(), true);
        return false;
    }
    g_state_menu = true;
    say(slot_sheet_speech(g_state_slot), true);
    return true;
}

void begin_state_op(bool save, int slot) {
    slot = clamp_state_slot(slot);
    g_state_slot = slot;
    if (!g_slot_hotkey) {
        say(slot_unavailable_speech(), true);
        return;
    }
    const std::string path = state_slot_path(g_paths.state_dir, g_paths.rom, slot);
    if (!save && !path.empty() && slot_stamp(path).empty()) {
        // Nothing to restore: saying so beats a silent failed load.
        say(slot_missing(slot), true);
        return;
    }
    StateOp op;
    op.active = true;
    op.save = save;
    op.slot = slot;
    op.deadline = g_frame + kStateOpFrames;
    op.epoch = g_runtime_state_epoch;
    op.path = path;
    op.before = save ? slot_stamp(path) : std::string();
    g_state_op = op;
    say(save ? slot_save_request(slot) : slot_load_request(slot), true);
    g_slot_hotkey(slot, save ? 1 : 0);
}

// The confirmation is evidence, not an assumption: a save is done when the
// slot's file changed, a load when the runtime's state epoch moved (it is
// bumped on every restoration, which is why the emulator's own view policy
// watches it too).
void poll_state_op() {
    if (!g_state_op.active) return;
    const int slot = g_state_op.slot;
    if (g_state_op.save) {
        if (!g_state_op.path.empty()) {
            const std::string now = slot_stamp(g_state_op.path);
            if (!now.empty() && now != g_state_op.before) {
                g_state_op.active = false;
                say(slot_saved(slot), true);
                return;
            }
        }
    } else if (g_runtime_state_epoch != g_state_op.epoch) {
        g_state_op.active = false;
        say(slot_loaded(slot), true);
        return;
    }
    if (g_frame >= g_state_op.deadline) {
        const bool save = g_state_op.save;
        const bool known = !g_state_op.path.empty();
        g_state_op.active = false;
        if (known) say(save ? slot_save_failed(slot) : slot_load_failed(slot), true);
    }
}

// Save states are a field action: offering them mid-menu or mid-battle would
// put a state in the middle of a screen the player is reading.
bool state_menu_allowed(const SceneState& s) {
    // A tap in the top-left fifth is inside the corner zone, but while text is
    // up that tap means "advance the message". Stealing it opened the save
    // sheet on the first tap of every dialogue box — and the sheet's own tap
    // would then save instead of advancing. It is a field action, so it waits
    // until no printer or script wait owns the input.
    return s.kind == SceneKind::Overworld && !s.menu.live && !s.list.live &&
           !s.battle.active && !s.text.waiting && !s.text.printing &&
           !s.text.script_wait_button && !s.field.controls_locked &&
           !s.field.fading;
}

bool corner_tap(const gbarecomp::TouchFrameInfo* frame) {
    if (!frame || !frame->gestures) return false;
    const float width =
        frame->view_width ? static_cast<float>(frame->view_width) : 240.0f;
    const float height =
        frame->view_height ? static_cast<float>(frame->view_height) : 160.0f;
    for (std::size_t i = 0; i < frame->gesture_count; ++i) {
        const gbarecomp::Gesture& g = frame->gestures[i];
        if (g.kind != gbarecomp::GestureKind::Tap || !g.start_in_view) continue;
        if (g.start_view_x <= width * kStateCornerFraction &&
            g.start_view_y <= height * kStateCornerFraction)
            return true;
    }
    return false;
}

// While the sheet is open it owns the frame's gestures: tap saves, swipe up
// loads, swipe left/right changes the slot, two-finger tap closes. The frame's
// synthesized keys are dropped so a tap that dismisses the sheet cannot also
// walk the player or confirm a game prompt.
void state_menu_gestures(const gbarecomp::TouchFrameInfo* frame) {
    if (!frame || !frame->gestures) return;
    // One gesture per frame. A multitouch frame can carry a tap and a swipe
    // together; processing both made a single touch save and then load the same
    // slot (the tap closes the sheet and starts a save, the swipe then starts a
    // load). The sheet's first recognised action is the player's action.
    for (std::size_t i = 0; i < frame->gesture_count; ++i) {
        const gbarecomp::Gesture& g = frame->gestures[i];
        switch (g.kind) {
            case gbarecomp::GestureKind::Tap:
                close_state_menu(nullptr);
                begin_state_op(true, g_state_slot);
                return;
            case gbarecomp::GestureKind::Swipe:
                if (g.swipe == gbarecomp::SwipeDirection::Up) {
                    close_state_menu(nullptr);
                    begin_state_op(false, g_state_slot);
                } else if (g.swipe == gbarecomp::SwipeDirection::Right) {
                    g_state_slot = next_state_slot(g_state_slot);
                    say(slot_sheet_after_slot_speech(g_state_slot), true);
                } else if (g.swipe == gbarecomp::SwipeDirection::Left) {
                    g_state_slot = prev_state_slot(g_state_slot);
                    say(slot_sheet_after_slot_speech(g_state_slot), true);
                } else {
                    close_state_menu("Closed.");
                }
                return;
            case gbarecomp::GestureKind::TwoFingerTap:
            case gbarecomp::GestureKind::Back:
            case gbarecomp::GestureKind::LongPress:
                close_state_menu("Closed.");
                return;
            default: break;
        }
    }
}

// ── Surfaces ─────────────────────────────────────────────────────────────

// Identity of "what the player is choosing on". A change means the captured
// label list belongs to a different menu and must be rebuilt.
std::uint32_t surface_key(const SceneState& s) {
    if (s.menu.live)
        return 0x10000000u | (static_cast<std::uint32_t>(s.menu.window) << 8) |
               (s.start_menu ? 1u : 0u);
    if (s.list.live)
        return 0x20000000u | (static_cast<std::uint32_t>(s.list.task) << 8) | s.list.window;
    if (s.battle.active && s.battle.control != BattleControl::None)
        return 0x30000000u | static_cast<std::uint32_t>(s.battle.control);
    return 0x40000000u | static_cast<std::uint32_t>(s.kind);
}

bool window_is_menu(const SceneState& s, std::uint32_t window) {
    return s.menu.live && window == s.menu.window;
}

bool window_is_list(const SceneState& s, std::uint32_t window) {
    return s.list.live && window == s.list.window;
}

// In a battle, while an input menu is up, every window except the message
// window (B_WIN_MSG = 0) holds menu labels. With no menu up, battle text is
// dialogue.
bool window_is_battle_labels(const SceneState& s, std::uint32_t window) {
    return s.battle.active && s.battle.control != BattleControl::None && window != 0;
}

// Which windows have been seen holding menu labels. A menu prints its entries
// the frame it opens, and the classifier needs a frame or two to call it a menu;
// on a reopen the prints can arrive before that, and they were then read out as
// dialogue while the labels behind them stayed empty - so the Start menu said
// "POKéMON BAG" once and then only "Option 2 of 6". A window that has held menu
// labels keeps being read as one for as long as a menu is up.
std::uint32_t g_menu_windows = 0;

bool window_holds_labels(const SceneState& s, std::uint32_t window) {
    // A label window is only a label window while the menu that drew it is up.
    // This set used to survive the whole session, so once any script Yes/No
    // prompt had printed into the message window, every battle sentence
    // printed into that same window afterwards was filed as a menu label - and
    // labels are never spoken as dialogue. That is the "printer misses text"
    // report: the text was captured, then silently dropped here.
    const bool surface = s.menu.live || s.start_menu ||
                         (s.battle.active && s.battle.control != BattleControl::None);
    if (!surface) {
        g_menu_windows = 0;
        return false;
    }
    if (window_is_menu(s, window) || window_is_battle_labels(s, window)) {
        if (window < 32) g_menu_windows |= 1u << window;
        return true;
    }
    // The battle message window (B_WIN_MSG = 0) is text whatever else is up.
    if (s.battle.active && window == 0) return false;
    return window < 32 && (g_menu_windows & (1u << window)) != 0;
}

// ── Labels ───────────────────────────────────────────────────────────────

const char* const kActionLabels[4] = {"Fight", "Bag", "Pok\xC3\xA9mon", "Run"};
const char* const kSafariLabels[4] = {"Ball", "Pok\xC3\xA9" " Block", "Go near", "Run"};

std::string move_name(const Mem& m, int move) {
    if (move <= 0 || move > 354) return {};
    return decode(m, addr::gMoveNames + static_cast<std::uint32_t>(move) * 13, 13);
}

std::string species_name(const Mem& m, int species) {
    // gSpeciesNames is 0x11B4 bytes in BPEE and one name is 11 bytes: 412
    // entries. A corrupt summary species must not decode the table after it.
    constexpr int kSpeciesCount = 412;
    if (species <= 0 || species >= kSpeciesCount) return {};
    return decode(m, addr::gSpeciesNames + static_cast<std::uint32_t>(species) * 11, 11);
}

std::string type_name(const Mem& m, int type) {
    if (type < 0 || type > 17) return {};
    return decode(m, addr::gTypeNames + static_cast<std::uint32_t>(type) * 7, 7);
}

// ListMenu item name: the task's ListMenu template starts at the task data
// (task + 8); items (const struct ListMenuItem *) is its first field and each
// entry is 8 bytes { const u8 *name; s32 id; }.
std::string list_item_name(const Mem& m, const ListState& l, int index) {
    if (index < 0 || index >= l.total) return {};
    const std::uint32_t task = addr::gTasks + static_cast<std::uint32_t>(l.task) * off::kTaskSize;
    const std::uint32_t items = m.u32(task + 0x08);
    if (!items || !m.ptr(items, 8)) return {};
    const std::uint32_t name = m.u32(items + static_cast<std::uint32_t>(index) * 8u);
    if (!name || !m.ptr(name, 1)) return {};
    return decode(m, name, 24);
}

std::string menu_label(const MenuState& menu, int index) {
    const int slot = index - menu.min;
    const auto in = [&](const LabelSet& set) -> const std::string* {
        if (set.window != menu.window) return nullptr;
        if (slot < 0 || slot >= static_cast<int>(set.labels.size())) return nullptr;
        return &set.labels[slot];
    };
    if (const std::string* live = in(g_labels)) return *live;
    if (const std::string* before = in(g_labels_prev)) return *before;
    return {};
}

std::string action_label(BattleControl control, int index) {
    if (index < 0 || index > 3) return {};
    return (control == BattleControl::SafariAction ? kSafariLabels : kActionLabels)[index];
}

std::string move_speech(const Mem& m, const emerald::touch::BattleState& b, int slot) {
    const std::uint32_t mon = addr::gBattleMons + static_cast<std::uint32_t>(b.battler) * 0x58;
    const int move = m.u16(mon + 0x0C + 2 * slot);
    if (!move) return "Empty slot.";
    std::string out = move_name(m, move);
    if (out.empty()) out = "Move";
    const std::uint32_t mv = addr::gBattleMoves + static_cast<std::uint32_t>(move) * 12;
    const std::string type = type_name(m, m.u8(mv + 2));
    const int base_pp = m.u8(mv + 4);
    const int bonus = (m.u8(mon + 0x3B) >> (2 * slot)) & 3;
    const int max_pp = base_pp + base_pp * 20 * bonus / 100;
    char tail[64];
    std::snprintf(tail, sizeof(tail), ", %s, PP %d of %d.", type.empty() ? "unknown type"
                                                                        : type.c_str(),
                  m.u8(mon + 0x24 + slot), max_pp);
    return out + tail;
}

// Every battler on the field, with the one number a fight cannot be played
// without. The game draws HP bars; a player who cannot see them has no way to
// know whether to attack, switch or heal, and the message log only says
// "fainted" once it is too late to decide anything.
std::string battle_field_speech(const Mem& m) {
    const int count = std::min<int>(4, m.u8(addr::gBattlersCount));
    std::string out;
    for (int i = 0; i < count; ++i) {
        const std::uint32_t mon = addr::gBattleMons + static_cast<std::uint32_t>(i) * 0x58;
        const int max_hp = m.u16(mon + 0x2C);
        if (max_hp <= 0) continue;
        const int hp = m.u16(mon + 0x28);
        const int level = m.u8(mon + 0x2A);
        std::string name = decode(m, mon + 0x30, 11);
        if (name.empty()) name = "Pok\xC3\xA9mon";
        const bool foe = (i & 1) != 0;
        char part[128];
        std::snprintf(part, sizeof(part), "%s%s%s level %d, %d of %d HP%s.",
                      out.empty() ? "" : " ", foe ? "Foe " : "", name.c_str(), level,
                      hp, max_hp, hp == 0 ? ", fainted" : "");
        out += part;
    }
    return out;
}

// The party, as a whole. The party screen's own labels only give names, so
// choosing which Pokémon to send out was a guess between identical-looking
// entries: the numbers that decide it live in the party structures.
std::string party_field_speech(const Mem& m) {
    const int count = std::min<int>(6, m.u8(addr::gPlayerPartyCount));
    std::string out;
    for (int i = 0; i < count; ++i) {
        const std::uint32_t mon = addr::gPlayerParty + static_cast<std::uint32_t>(i) * 0x64;
        const int level = m.u8(mon + 0x54);
        const int hp = m.u16(mon + 0x56);
        const int max_hp = m.u16(mon + 0x58);
        // Egg check: is_egg flag is bit 2 at offset 0x13 in the party Pokémon struct.
        // An egg has level 0, HP 0, max_hp 0, but a valid species. The nickname
        // may be empty or "EGG" - don't rely on it.
        const bool is_egg = (m.u8(mon + 0x13) & 0x04) != 0;
        std::string name = decode(m, mon + 0x08, 10);
        if (is_egg) {
            if (!out.empty()) out += ' ';
            out += "EGG.";
            continue;
        }
        if (max_hp <= 0) {
            // Fainted Pokémon have hp 0 but non-zero max_hp, so they take the
            // ordinary path. A max_hp of 0 with no egg flag is invalid data.
            continue;
        }
        if (name.empty()) name = "Pok\xC3\xA9mon";
        char part[128];
        std::snprintf(part, sizeof(part), "%s%s level %d, %d out of %d HP%s.",
                      out.empty() ? "" : " ", name.c_str(), level, hp, max_hp,
                      hp == 0 ? ", fainted" : "");
        out += part;
    }
    return out;
}

// The bag. Its screen is not a ListMenu whose entries are the items: the only
// entry the list carries is "CLOSE BAG", and the item rows are drawn by the bag
// menu itself without passing through the text printer, so a player with a Poké
// Ball in the pocket heard "Bag. CLOSE BAG, 1 of 1." and nothing else. The
// contents are read from the save block instead, and named from the game's own
// item table.
std::string item_name(const Mem& m, int id) {
    // gItems is 0x40CC bytes in BPEE (symbols/imported_data_symbols.tsv), and
    // one entry is kItemSize (0x2C): 377 entries. A corrupted save or a glitch
    // can put a larger id in a bag/summary slot; decoding it read past the item
    // table into whatever ROM data followed. Callers fall back to "item N".
    constexpr int kItemCount = 377;
    if (id <= 0 || id >= kItemCount) return {};
    std::string name = decode(m, addr::gItems + static_cast<std::uint32_t>(id) * addr::kItemSize, 14);
    return name;
}

// The bag works like any other menu, so it reads like one: whichever row the
// cursor is on, with where it sits and how many are carried. The bag's own
// pocket and cursor live in gBagPosition; its rows are not a ListMenu, so
// nothing else reports them.
struct BagPocket {
    std::uint32_t offset;
    int slots;
    const char* name;
};
// gBagPosition.pocket is the *display* order of the tabs - ITEMS, POKE BALLS,
// TM/HM, BERRIES, KEY ITEMS (constants/item.h's ITEMS_POCKET..KEY_ITEMS_POCKET) -
// not the POCKET_* enum, which numbers key items second. Reading it as the enum
// made the Poké Balls tab answer "Empty" while the ball was plainly there.
const BagPocket kBagPockets[5] = {
    {addr::kBagItems, 30, "Items"},
    {addr::kBagPokeBalls, 16, "Pok\xC3\xA9 balls"},
    {addr::kBagTmHm, 64, "TMs and HMs"},
    {addr::kBagBerries, 46, "Berries"},
    {addr::kBagKeyItems, 30, "Key items"},
};

int bag_pocket(const Mem& m) {
    const int pocket = m.u8(addr::gBagPosition + addr::kBagPocket);
    return pocket >= 0 && pocket < 5 ? pocket : -1;
}

int bag_cursor(const Mem& m, int pocket) {
    if (pocket < 0) return 0;
    return m.u16(addr::gBagPosition + addr::kBagCursor + static_cast<std::uint32_t>(pocket) * 2);
}

// "Poké balls. POKé BALL, 1 of 1, 1 in the bag." A quantity is stored XORed with
// the save's encryption key (item.c's GetBagItemQuantity), so the raw word is not
// the number carried: one Poké Ball reads back as 4762 until the key is applied.
std::string bag_cursor_speech(const Mem& m, bool with_pocket) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 > 0x02040000u) return {};
    const int pocket = bag_pocket(m);
    if (pocket < 0) return {};
    const std::uint32_t key = m.u32(m.u32(addr::gSaveBlock2Ptr) + 0xAC);
    const BagPocket& p = kBagPockets[pocket];
    const int cursor = bag_cursor(m, pocket);

    int total = 0;
    int id = 0;
    int count = 0;
    for (int i = 0; i < p.slots; ++i) {
        const std::uint32_t slot = sb1 + p.offset + static_cast<std::uint32_t>(i) * 4;
        const int slotId = m.u16(slot);
        if (slotId <= 0) continue;
        if (total == cursor) {
            id = slotId;
            count = m.u16(slot + 2) ^ key;
        }
        ++total;
    }

    std::string out;
    if (with_pocket) {
        out += p.name;
        out += ". ";
    }
    if (total == 0) return out + "Empty.";
    if (cursor >= total) return out + "Close bag.";
    std::string name = item_name(m, id);
    if (name.empty()) name = "Item " + std::to_string(id);
    char tail[96];
    std::snprintf(tail, sizeof(tail), "%s, %d of %d, %d in the bag.", name.c_str(), cursor + 1,
                  total, count);
    return out + tail;
}

// The PC box. The grid is drawn by the storage system itself, so nothing
// reports it as a menu or a list and the player heard only `PC storage.` while
// moving over 30 silent slots. The box under the cursor comes from the storage
// struct (current box, box names, 30 boxed Pokémon) and the cursor from the two
// storage cursor fields: CURSOR_AREA_IN_BOX 0, IN_PARTY 1, BOX_TITLE 2,
// BUTTONS 3 (pokemon_storage_system.c). A boxed Pokémon's nickname is plain text
// in the box struct, so it can be named without decrypting its substructs.
std::string storage_speech(const Mem& m) {
    const std::uint32_t store = m.u32(kStoragePtr);
    if (store < 0x02000000u || store > 0x0203FFFFu) return {};
    const int area = m.u8(kStorageCursorArea);
    const int pos = m.u8(kStorageCursorPos);
    // TOTAL_BOXES_COUNT is 14 (pokemon_storage_system.h). A currentBox outside
    // 0..13 means the struct is mid-write or corrupt; indexing boxNames with it
    // used to walk past the end of the storage struct into unrelated EWRAM and
    // read whatever bytes were there as a box name and a party nickname.
    const int box = std::min<int>(13, m.u8(store));
    std::string box_name =
        decode(m, store + kStorageBoxNames + static_cast<std::uint32_t>(box) * 9, 8);
    if (box_name.empty()) box_name = "Box " + std::to_string(box + 1);
    char line[160];
    if (area == 0) {
        if (pos < 0 || pos >= kBoxSlots) return box_name;
        const std::uint32_t mon = store + kStorageBoxes +
            static_cast<std::uint32_t>(box * kBoxSlots + pos) * kBoxMonSize;
        const std::string nick = decode(m, mon + 0x08, 10);
        std::snprintf(line, sizeof(line), "%s. Slot %d of %d, %s", box_name.c_str(),
                      pos + 1, kBoxSlots, nick.empty() ? "empty." : (nick + ".").c_str());
        return line;
    }
    if (area == 1) {
        const int count = std::min<int>(6, m.u8(addr::gPlayerPartyCount));
        if (pos < count) {
            const std::string nick = decode(
                m, addr::gPlayerParty + static_cast<std::uint32_t>(pos) * 0x64 + 0x08, 10);
            if (!nick.empty()) {
                std::snprintf(line, sizeof(line), "%s. Party slot %d of %d, %s",
                              box_name.c_str(), pos + 1, count, nick.c_str());
                return line;
            }
        }
        std::snprintf(line, sizeof(line), "%s. Party slot %d of %d, empty.",
                      box_name.c_str(), pos + 1, count);
        return line;
    }
    if (area == 2) return box_name + ". Box title.";
    return box_name + ". Buttons: party and close box.";
}

std::string target_speech(const Mem& m, int battler) {
    const std::uint32_t mon = addr::gBattleMons + static_cast<std::uint32_t>(battler) * 0x58;
    std::string name = decode(m, mon + 0x30, 11);
    if (name.empty()) name = "Pokémon";
    return name + ((m.u8(addr::gBattlerPositions + battler) & 1) ? ", foe" : ", ally");
}

// ── Name entry ───────────────────────────────────────────────────────────

// The naming screen is the one screen the touch policy cannot describe as a
// menu or a list: it is a three-page keyboard the game draws from its own ROM
// tables, and the cursor's row and column are the cursor sprite's data fields.
// Reading those is enough to say what the cursor is on, exactly as the screen
// shows it. Nothing is written: the player moves the cursor with the pad and
// presses A, as a sighted player does, and speech follows the cursor.
struct NamingKey {
    bool valid = false;
    bool button = false;   // cursor is in the button column
    int page = 0;          // KBPAGE_*: 0 symbols, 1 upper case, 2 lower case
    int keyboard = 1;      // KEYBOARD_*: 0 lower, 1 upper, 2 symbols
    int row = 0;
    int column = 0;
    int columns = 8;       // keys in this page's rows; the buttons sit past it
    std::string key;       // the character or button under the cursor
};

// Struct NamingScreenData offsets (pinned decomp revision).
constexpr std::uint32_t kNamingTextBuffer = 0x1800;   // u8[16], game charset
constexpr std::uint32_t kNamingCurrentPage = 0x1E22;  // u8
constexpr std::uint32_t kNamingCursorSprite = 0x1E23; // u8 sprite id
constexpr std::uint32_t kSpriteData = 0x2E;           // struct Sprite::data[0]
constexpr std::uint32_t kSpriteSize = 0x44;

bool naming_state(const Mem& m, NamingKey* out) {
    const std::uint32_t data = m.u32(addr::sNamingScreen);
    if (data < 0x02000000u || data >= 0x02040000u) return false;
    const std::uint8_t page = m.u8(data + kNamingCurrentPage);
    if (page > 2) return false;
    const std::uint8_t keyboard = m.u8(addr::sPageToKeyboardId + page);
    if (keyboard > 2) return false;
    const std::uint8_t sprite = m.u8(data + kNamingCursorSprite);
    if (sprite >= 64) return false;
    const std::uint32_t cursor = addr::gSprites +
        static_cast<std::uint32_t>(sprite) * kSpriteSize + kSpriteData;
    const int column = m.s16(cursor);
    const int row = m.s16(cursor + 2);
    const int columns = m.u8(addr::sPageColumnCounts + keyboard);
    if (column < 0 || column > columns || row < 0 || row > 3) return false;
    out->valid = true;
    out->page = page;
    out->keyboard = keyboard;
    out->columns = columns;
    out->column = column;
    out->row = row;
    out->button = column >= columns;
    if (out->button) {
        switch (row) {
            case 0: out->key = "Change page"; break;
            case 1: out->key = "Backspace"; break;
            default: out->key = "OK"; break;
        }
    } else {
        const std::uint32_t index = addr::sKeyboardChars +
            static_cast<std::uint32_t>((keyboard * 4 + row) * 8 + column);
        out->key = decode(m, index, 1);
    }
    return true;
}

std::string naming_page_name(int page) {
    switch (page) {
        case 1: return "Upper case letters";
        case 2: return "Lower case letters";
        default: return "Symbols";
    }
}

// A single character as speech: the letters and digits are read as themselves
// by the synthesizer, the rest by name.
std::string naming_char_speech(const std::string& key) {
    if (key.empty() || key == " ") return "blank";
    if (key == ".") return "period";
    if (key == ",") return "comma";
    if (key == "!") return "exclamation mark";
    if (key == "?") return "question mark";
    if (key == "-") return "hyphen";
    if (key == "/") return "slash";
    if (key == "\xE2\x80\xA6") return "ellipsis";
    if (key == "\xE2\x80\x9C" || key == "\xE2\x80\x9D") return "quote";
    if (key == "\xE2\x80\x98" || key == "\xE2\x80\x99") return "apostrophe";
    if (key == "\xE2\x99\x82") return "male sign";
    if (key == "\xE2\x99\x80") return "female sign";
    return key;
}

std::string naming_typed(const Mem& m) {
    const std::uint32_t data = m.u32(addr::sNamingScreen);
    if (data < 0x02000000u || data >= 0x02040000u) return std::string();
    return decode(m, data + kNamingTextBuffer, 16);
}

// Where the cursor is, in the words a player can act on.
std::string naming_speech(const NamingKey& key, const std::string& typed) {
    std::string out = naming_char_speech(key.key);
    if (!key.button) {
        out += ", row " + std::to_string(key.row + 1) + " of 4, column " +
               std::to_string(key.column + 1) + " of " + std::to_string(key.columns);
    }
    out += ".";
    if (!typed.empty()) out += " Name so far: " + typed + ".";
    return out;
}

int list_index(const ListState& l) { return l.scroll + l.selected; }

// The Mart's window shapes (prices, the count box, the wallet) are rebuilt from
// the printed pieces; defined beside the print path below, declared here because
// the menu path needs the same rewriting for the count box.
std::string shop_message(const std::string& text);

// Fill `out` with what the current selection is. Returns false when the label
// could not be resolved (so the caller can wait a frame for captured labels).
bool item_speech(const SceneState& s, const Mem& m, std::string* out,
                 bool navigating = false) {
    // While a message box is up the cursor is not what the player is looking at,
    // and reading it out answers the question that was asked two presses ago.
    // Saying nothing leaves the caller free to speak the message instead.
    //
    // That reasoning does not hold while the player is moving the cursor: a
    // Yes/No prompt draws its question in the message window and then the player
    // moves between YES and NO, and the guard made every one of those moves
    // silent. A navigation caller passes navigating=true and always hears the
    // row it landed on.
    const bool text_up = !navigating && !s.battle.active &&
                         m.u8(addr::sFieldMessageBoxMode) != 0;
    if (s.menu.live && !text_up) {
        const MenuState& menu = s.menu;
        const int count = menu.max - menu.min + 1;
        const int pos = menu.cursor - menu.min + 1;
        std::string label = menu_label(menu, menu.cursor);
        // The quantity box arrives as a menu row whose label is the printed
        // "×01" (decoded as "times01"), so the shape fix has to reach this path
        // too, not only the two text paths.
        if (s.kind == SceneKind::Shop && !label.empty()) {
            std::string fixed = shop_message(label);
            if (!fixed.empty() && fixed.back() == '.') fixed.pop_back();
            if (!fixed.empty()) label = fixed;
        }
        if (label.empty()) {
            // No name captured yet. Nothing is better than a number: the caller
            // defers for 20 frames, and a menu whose rows never arrive (the
            // Start menu reopened without reprinting its rows, an area banner
            // filed as a row) used to announce "Option 3 of 6." in the middle
            // of the overworld. The five-fix rule this layer follows is that a
            // menu row is named or not spoken at all.
            out->clear();
            return false;
        }
        *out = label;
        if (count > 2) *out += ", " + std::to_string(pos) + " of " + std::to_string(count);
        *out += ".";
        return true;
    }
    // The bag's rows are its own, so both the list path and read-status ask the
    // pockets rather than the list: that is where the quantity is.
    if (s.kind == SceneKind::Bag) {
        const std::string here = bag_cursor_speech(m, false);
        if (!here.empty()) {
            *out = here;
            return true;
        }
    }
    if (s.list.live) {
        const ListState& l = s.list;
        const int index = list_index(l);
        std::string label = list_item_name(m, l, index);
        if (label.empty()) {
            *out = "Item " + std::to_string(index + 1) + " of " + std::to_string(l.total) + ".";
            return false;
        }
        *out = label + ", " + std::to_string(index + 1) + " of " + std::to_string(l.total) + ".";
        return true;
    }
    if (s.battle.active) {
        const auto& b = s.battle;
        switch (b.control) {
            case BattleControl::Action:
            case BattleControl::SafariAction: {
                *out = action_label(b.control, b.action_cursor);
                if (out->empty()) *out = "Choice";
                // The action menu is a 2x2 grid, not a list: FIGHT and BAG on the
                // top row, POKéMON and RUN below. "1 of 4" made a player press
                // down for BAG and land on POKéMON, so the position is what is
                // said - it is what the screen shows.
                static const char* const kWhere[4] = {
                    "top left", "top right", "bottom left", "bottom right"};
                const int at = b.action_cursor & 3;
                *out += ", " + std::string(kWhere[at]) + ".";
                return true;
            }
            case BattleControl::Move: {
                *out = move_speech(m, b, b.move_cursor) + " " +
                       std::to_string(b.move_cursor + 1) + " of " +
                       std::to_string(std::max(1, static_cast<int>(b.moves)));
                return true;
            }
            case BattleControl::Target: {
                const int count = std::min<int>(4, m.u8(addr::gBattlersCount));
                *out = target_speech(m, b.target_cursor) + ". " +
                       std::to_string(b.target_cursor + 1) + " of " +
                       std::to_string(std::max(1, count)) + ".";
                return true;
            }
            case BattleControl::YesNo:
                *out = b.target_cursor == 0 ? "Yes." : "No.";
                return true;
            case BattleControl::MoveSwitch: {
                // SELECT on the move list is not "forget a move": it swaps the
                // highlighted move with the slot the second cursor is on
                // (battle_controller_player.c HandleMoveSwitching: both moves
                // and their PP are exchanged). The old line said "forget", so a
                // player who only wanted to reorder their moves heard that they
                // were about to delete one, and the destination slot was never
                // named at all.
                const int slots = std::max(1, static_cast<int>(b.moves));
                *out = "Moving " + move_speech(m, b, b.move_cursor) +
                       " Swap with slot " + std::to_string(b.target_cursor + 1) +
                       " of " + std::to_string(slots) + ": " +
                       move_speech(m, b, b.target_cursor);
                return true;
            }
            case BattleControl::Other:
            case BattleControl::None:
                break;
        }
    }
    return false;
}

// ── Status text (what read-status says) ──────────────────────────────────

std::string menu_all_speech(const MenuState& menu) {
    const int count = menu.max - menu.min + 1;
    std::string items;
    int listed = 0;
    for (int i = menu.min; i <= menu.max; ++i) {
        const std::string label = menu_label(menu, i);
        if (label.empty()) continue;
        if (!items.empty()) items += ", ";
        items += label;
        ++listed;
    }
    std::string out = "Menu, " + std::to_string(count) +
                      (count == 1 ? " option" : " options");
    if (listed > 0) out += ": " + items;
    out += '.';
    const int pos = menu.cursor - menu.min + 1;
    const std::string selected = menu_label(menu, menu.cursor);
    out += " Selected: ";
    out += selected.empty() ? ("option " + std::to_string(pos)) : selected;
    out += ", " + std::to_string(pos) + " of " + std::to_string(count) + ".";
    return out;
}

std::string list_all_speech(const Mem& m, const ListState& l) {
    std::string out = "List, " + std::to_string(l.total) +
                      (l.total == 1 ? " item. " : " items. ");
    // Long lists are read by name, but bounded: a bag list can carry a whole
    // pocket, and the count plus the rest is enough after two dozen entries.
    const int cap = std::min(l.total, 24);
    for (int i = 0; i < cap; ++i) {
        const std::string label = list_item_name(m, l, i);
        if (label.empty()) continue;
        out += std::to_string(i + 1) + ": " + label + ". ";
    }
    if (l.total > cap) out += "and " + std::to_string(l.total - cap) + " more. ";
    const int index = list_index(l);
    const std::string selected = list_item_name(m, l, index);
    out += "Selected: ";
    out += selected.empty() ? ("item " + std::to_string(index + 1)) : selected;
    out += ", " + std::to_string(index + 1) + " of " + std::to_string(l.total) + ".";
    return out;
}

// The bag's rows never reach ListMenu, so its whole contents come from the save
// block: every occupied slot in the pocket, with the quantity in the bag.
std::string bag_all_speech(const Mem& m) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 > 0x02040000u) return {};
    const int pocket = bag_pocket(m);
    if (pocket < 0) return {};
    const std::uint32_t key = m.u32(m.u32(addr::gSaveBlock2Ptr) + 0xAC);
    const BagPocket& p = kBagPockets[pocket];
    std::string items;
    int total = 0;
    for (int i = 0; i < p.slots; ++i) {
        const std::uint32_t slot = sb1 + p.offset + static_cast<std::uint32_t>(i) * 4;
        const int id = m.u16(slot);
        if (id <= 0) continue;
        const int count = m.u16(slot + 2) ^ key;
        std::string name = item_name(m, id);
        if (name.empty()) name = "Item " + std::to_string(id);
        if (!items.empty()) items += ", ";
        items += name;
        if (count != 1) items += " times " + std::to_string(count);
        ++total;
    }
    std::string out = p.name;
    out += ". ";
    if (total == 0) return out + "Empty.";
    out += std::to_string(total) + (total == 1 ? " item: " : " items: ") + items + ". ";
    const std::string selected = bag_cursor_speech(m, false);
    if (!selected.empty()) out += "Selected: " + selected;
    return out;
}

// Options is not an sMenu: its six rows live in the option_menu task while the
// screen is open, and SaveBlock2 is written only when the screen is left. The
// read key used to answer just "Options." at any point. Reading SaveBlock2
// alone would also answer the values from before the player's edits, so the
// live task data[1..6] is preferred and SaveBlock2 is the fallback while the
// screen is still fading in or has already saved.
std::string options_speech(const Mem& m) {
    static const char* const kTextSpeed[] = {"SLOW", "MID", "FAST"};
    static const char* const kOnOff[] = {"ON", "OFF"};
    static const char* const kBattleStyle[] = {"SHIFT", "SET"};
    static const char* const kSound[] = {"MONO", "STEREO"};
    static const char* const kButton[] = {"NORMAL", "LR", "L equals A"};
    static const char* const kRow[] = {"TEXT SPEED", "BATTLE SCENE", "BATTLE STYLE",
                                       "SOUND", "BUTTON MODE", "FRAME", "CANCEL"};
    int cursor = -1, text = -1, scene = -1, style = -1, sound = -1, button = -1,
        frame = -1;
    bool live = false;
    for (int i = 0; i < 16 && !live; ++i) {
        const std::uint32_t task =
            addr::gTasks + static_cast<std::uint32_t>(i) * off::kTaskSize;
        if (!m.u8(task + off::kTaskActive)) continue;
        if ((m.u32(task + off::kTaskFunc) & ~1u) != fn::Task_OptionMenuProcessInput)
            continue;
        auto d = [&](int n) {
            return static_cast<int>(m.s16(task + off::kTaskData + n * 2));
        };
        cursor = d(0);
        text = d(1);
        scene = d(2);
        style = d(3);
        sound = d(4);
        button = d(5);
        frame = d(6);
        live = true;
    }
    if (!live) {
        const std::uint32_t sb2 = m.u32(addr::gSaveBlock2Ptr);
        if (sb2 >= 0x02000000u && sb2 <= 0x02040000u) {
            const std::uint16_t bits = m.u16(sb2 + 0x14);
            button = m.u8(sb2 + 0x13);
            text = bits & 7;
            frame = (bits >> 3) & 0x1F;
            sound = (bits >> 8) & 1;
            style = (bits >> 9) & 1;
            scene = (bits >> 10) & 1;
        }
    }
    if (text < 0) return "Options.";
    std::string out = "Options.";
    if (text >= 0 && text < 3) out += " Text speed " + std::string(kTextSpeed[text]) + ".";
    if (scene == 0 || scene == 1)
        out += " Battle scene " + std::string(kOnOff[scene]) + ".";
    if (style == 0 || style == 1)
        out += " Battle style " + std::string(kBattleStyle[style]) + ".";
    if (sound == 0 || sound == 1)
        out += " Sound " + std::string(kSound[sound]) + ".";
    if (button >= 0 && button < 3)
        out += " Button mode " + std::string(kButton[button]) + ".";
    if (frame >= 0 && frame < 20)
        out += " Frame type " + std::to_string(frame + 1) + ".";
    if (cursor >= 0 && cursor < 7)
        out += " Selected: " + std::string(kRow[cursor]) + ".";
    return out;
}

// The Pokédex's counters are sprite digits, not strings. The Hoenn view counts
// in Hoenn order and the National view in national order, so a raw popcount of
// the national bitset is only right in National mode. The table below is the
// first 202 entries of sHoennToNationalOrder (src/pokemon.c), i.e. the Hoenn
// Dex's own order; the rest of that table is the old-Unown order and is not
// part of the 202-entry Hoenn Dex.
static const std::uint16_t kHoennToNational[202] = {
    252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263,
    264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275,
    276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287,
    288, 289, 63, 64, 65, 290, 291, 292, 293, 294, 295, 296,
    297, 118, 119, 129, 130, 298, 183, 184, 74, 75, 76, 299,
    300, 301, 41, 42, 169, 72, 73, 302, 303, 304, 305, 306,
    66, 67, 68, 307, 308, 309, 310, 311, 312, 81, 82, 100,
    101, 313, 314, 43, 44, 45, 182, 84, 85, 315, 316, 317,
    318, 319, 320, 321, 322, 323, 218, 219, 324, 88, 89, 109,
    110, 325, 326, 27, 28, 327, 227, 328, 329, 330, 331, 332,
    333, 334, 335, 336, 337, 338, 339, 340, 341, 342, 343, 344,
    345, 346, 347, 348, 174, 39, 40, 349, 350, 351, 120, 121,
    352, 353, 354, 355, 356, 357, 358, 359, 37, 38, 172, 25,
    26, 54, 55, 360, 202, 177, 178, 203, 231, 232, 127, 214,
    111, 112, 361, 362, 363, 364, 365, 366, 367, 368, 369, 222,
    170, 171, 370, 116, 117, 230, 371, 372, 373, 374, 375, 376,
    377, 378, 379, 380, 381, 382, 383, 384, 385, 386,
};

std::string pokedex_speech(const Mem& m) {
    const std::uint32_t sb2 = m.u32(addr::gSaveBlock2Ptr);
    if (sb2 < 0x02000000u || sb2 > 0x02040000u) return "Pok\xC3\xA9" "dex.";
    const std::uint32_t dex = sb2 + 0x18;   // struct Pokedex
    auto owned = [&](int national) {
        const int n = national - 1;
        return (m.u8(dex + 0x10 + n / 8) >> (n & 7)) & 1;
    };
    auto seen = [&](int national) {
        const int n = national - 1;
        return (m.u8(dex + 0x44 + n / 8) >> (n & 7)) & 1;
    };
    const bool national = m.u8(dex + 1) == 1 && m.u8(dex + 2) == 0xDA;
    int owned_count = 0, seen_count = 0;
    if (national) {
        for (int n = 1; n <= 386; ++n) {
            owned_count += owned(n);
            seen_count += seen(n);
        }
    } else {
        for (int i = 0; i < 202; ++i) {
            owned_count += owned(kHoennToNational[i]);
            seen_count += seen(kHoennToNational[i]);
        }
    }
    char out[160];
    std::snprintf(out, sizeof(out), "Pok\xC3\xA9" "dex. %s mode. %d seen, %d caught.",
                  national ? "National" : "Hoenn", seen_count, owned_count);
    return out;
}

// The trainer card is drawn with its own text but the card's values are what a
// player asks the read key for after the screen has settled. Name, ID, money,
// play time and badge count come straight from decomp offsets; a missing or
// half-loaded save block falls back to the screen name rather than inventing
// zeros.
std::string trainer_card_speech(const Mem& m) {
    const std::uint32_t sb2 = m.u32(addr::gSaveBlock2Ptr);
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb2 < 0x02000000u || sb2 > 0x02040000u) return "Trainer card.";
    if (sb1 < 0x02000000u || sb1 > 0x02040000u) return "Trainer card.";
    std::string name = decode(m, sb2, 8);
    if (name.empty()) name = "Player";
    const int id = m.u16(sb2 + 0x0A);
    // money.c: GetMoney() returns *moneyPtr ^ gSaveBlock2Ptr->encryptionKey,
    // and that key is a u32 at SaveBlock2 + 0xAC (not a u16). Reading the word
    // raw reported 939,612,744 against the card's MONEY 3000, and XORing only
    // the low half still left the key's high half in the number.
    const std::uint32_t money = m.u32(sb1 + 0x490) ^ m.u32(sb2 + 0xAC);
    const int hours = m.u16(sb2 + 0x0E);
    const int minutes = m.u8(sb2 + 0x10);
    int badges = 0;
    for (int i = 0; i < 8; ++i) {
        const int flag = 0x867 + i;   // FLAG_BADGE01_GET .. FLAG_BADGE08_GET
        if (m.u8(sb1 + 0x1270 + flag / 8) & (1u << (flag & 7))) ++badges;
    }
    char out[220];
    std::snprintf(out, sizeof(out),
                  "Trainer card. %s, ID %05d. %lu yen. Play time %d hour%s %d minute%s. "
                  "%d badge%s.",
                  name.c_str(), id, static_cast<unsigned long>(money), hours,
                  hours == 1 ? "" : "s", minutes, minutes == 1 ? "" : "s", badges,
                  badges == 1 ? "" : "s");
    return out;
}

// The summary screen keeps its live data in a heap struct, not in SaveBlock2:
// sMonSummaryScreen is a pointer in EWRAM (0x0203CF1C in BPEE) and its
// PokemonSummaryScreenData fields are the same names the decomp uses. The
// screen's own page cursor is at +0x40C0; the copied PokeSummary is at +0x70.
// Reading the pointer is what makes page changes work before the screen is
// closed; when there is no live screen, the last viewed party index and the
// party are the save-backed fallback.
std::string summary_speech(const Mem& m) {
    static const char* const kPage[] = {"Info", "Skills", "Battle Moves", "Contest Moves"};
    const std::uint32_t ptr = m.u32(addr::SummaryScreenData);
    const bool live = ptr >= 0x02000000u && ptr < 0x02040000u;
    const std::uint32_t sum = live ? ptr + 0x70 : 0;
    int page = 0;
    bool egg = false;
    int level = 0, hp = 0, max_hp = 0, atk = 0, def = 0, spatk = 0, spdef = 0, speed = 0;
    int held_item = 0;
    std::string name;
    std::uint16_t moves[4] = {};
    std::uint8_t pp[4] = {};
    if (live) {
        page = m.u8(ptr + 0x40C0);   // currPageIndex
        if (page < 0 || page > 3) page = 0;
        egg = m.u8(sum + 0x04) != 0;  // summary.isEgg
        if (egg) page = 0;
        level = m.u8(sum + 0x05);
        hp = m.u16(sum + 0x20);
        max_hp = m.u16(sum + 0x22);
        atk = m.u16(sum + 0x24);
        def = m.u16(sum + 0x26);
        spatk = m.u16(sum + 0x28);
        spdef = m.u16(sum + 0x2A);
        speed = m.u16(sum + 0x2C);
        held_item = m.u16(sum + 0x2E);  // summary.item
        for (int i = 0; i < 4; ++i) {
            moves[i] = m.u16(sum + 0x14 + i * 2);
            pp[i] = m.u8(sum + 0x1C + i);
        }
        name = decode(m, ptr + 0x0C + 0x08, 10);  // currentMon.box.nickname
        if (name.empty()) name = species_name(m, m.u16(sum));
    } else {
        const int count = std::min<int>(6, m.u8(addr::gPlayerPartyCount));
        if (count <= 0) return "Summary. No Pok\xC3\xA9mon data.";
        const int index = std::min(count - 1, static_cast<int>(m.u8(addr::SummaryLastViewedMon)));
        const std::uint32_t mon = addr::gPlayerParty + static_cast<std::uint32_t>(index) * 0x64;
        egg = (m.u8(mon + 0x13) & 0x04) != 0;  // BoxPokemon.isEgg
        level = m.u8(mon + 0x54);
        hp = m.u16(mon + 0x56);
        max_hp = m.u16(mon + 0x58);
        atk = m.u16(mon + 0x5A);
        def = m.u16(mon + 0x5C);
        speed = m.u16(mon + 0x5E);
        spatk = m.u16(mon + 0x60);
        spdef = m.u16(mon + 0x62);
        name = decode(m, mon + 0x08, 10);
    }
    if (name.empty()) name = "Pok\xC3\xA9mon";
    std::string out = "Summary. " + std::string(kPage[page]) + " page. " + name;
    if (egg) {
        out += ". This egg has not hatched.";
        return out;
    }
    out += ", level " + std::to_string(level) + ". HP " + std::to_string(hp) + " out of " +
           std::to_string(max_hp) + ".";
    if (page == 0 && held_item > 0) {
        std::string item = item_name(m, held_item);
        if (item.empty()) item = "item " + std::to_string(held_item);
        out += " Holding " + item + ".";
    }
    if (page == 1) {
        out += " Attack " + std::to_string(atk) + ", defense " + std::to_string(def) +
               ", special attack " + std::to_string(spatk) + ", special defense " +
               std::to_string(spdef) + ", speed " + std::to_string(speed) + ".";
    } else if (page == 2) {
        std::string list;
        for (int i = 0; i < 4; ++i) {
            if (moves[i] == 0) continue;
            if (!list.empty()) list += " ";
            std::string move = move_name(m, moves[i]);
            if (move.empty()) move = "Move " + std::to_string(moves[i]);
            list += "Move " + std::to_string(i + 1) + ": " + move + ", " +
                    std::to_string(pp[i]) + " PP.";
        }
        out += list.empty() ? " No moves." : " " + list;
    } else if (page == 3) {
        // The contest page draws its own category icon and appeal/jam hearts;
        // none of those are text, so reusing the battle-move line left a blind
        // player with no idea which contest a move belongs to or how it scores.
        std::string list;
        for (int i = 0; i < 4; ++i) {
            if (moves[i] == 0) continue;
            if (!list.empty()) list += " ";
            std::string move = move_name(m, moves[i]);
            if (move.empty()) move = "Move " + std::to_string(moves[i]);
            if (moves[i] >= 355) {  // gContestMoves has MOVES_COUNT (355) entries
                list += "Move " + std::to_string(i + 1) + ": " + move + ".";
                continue;
            }
            const std::uint32_t contest = addr::gContestMoves + static_cast<std::uint32_t>(moves[i]) * 8;
            const int effect = m.u8(contest);
            const int category = m.u8(contest + 1) & 7;
            const auto category_name = [&](int c) {
                if (c < 0 || c > 4) return std::string();
                const std::uint32_t ptr = m.u32(addr::gContestMoveTypeTextPointers + static_cast<std::uint32_t>(c) * 4);
                if (ptr < 0x08000000u || ptr >= 0x0A000000u) return std::string();
                return decode(m, ptr, 12);
            };
            std::string contest_name = category_name(category);
            if (contest_name.empty()) contest_name = "contest category " + std::to_string(category);
            list += "Move " + std::to_string(i + 1) + ": " + move + ", " + contest_name;
            if (effect >= 0 && effect < 64) {
                const std::uint32_t fx = addr::gContestEffects + static_cast<std::uint32_t>(effect) * 3;
                list += ", appeal " + std::to_string(m.u8(fx + 1)) +
                        ", jam " + std::to_string(m.u8(fx + 2));
            }
            list += ".";
        }
        out += list.empty() ? " No moves." : " " + list;
    }
    return out;
}

// A message box (or a dialogue-framed prompt) is on screen. sFieldMessageBoxMode
// stays set while the box waits for input; dialogue_box covers the frames where
// the classifier has the frame but the mode has not been written yet.
bool message_box_up(const SceneState& s, const Mem& m) {
    return s.text.dialogue_box || m.u8(addr::sFieldMessageBoxMode) != 0;
}

std::string status_text(const SceneState& s, const Mem& m) {
    if (s.kind == SceneKind::Naming) {
        NamingKey key;
        if (naming_state(m, &key))
            return "Name entry. " + naming_page_name(key.page) + ". " +
                   naming_speech(key, naming_typed(m));
        return "Name entry.";
    }
    std::string what;
    if (s.menu.live || s.list.live || (s.battle.active && s.battle.control != BattleControl::None))
        item_speech(s, m, &what);

    switch (s.kind) {
        case SceneKind::Overworld: {
            // The message box is the question, not the field. Reading the save
            // prompt said "Overworld. YES." - the cursor answered, and the
            // question it was answering was thrown away. While a box is up the
            // printed line leads, and a prompt's cursor follows it.
            if (message_box_up(s, m) && !g_message.empty()) {
                std::string answer;
                if (s.menu.live || s.list.live) item_speech(s, m, &answer, true);
                return answer.empty() ? g_message : g_message + " " + answer;
            }
            // On a puzzle map, plain "Overworld." leaves out the only thing
            // that matters: where the switch is, whether it is down, and which
            // way out of this tile. Saying it here costs nothing on ordinary
            // ground because a map with no puzzle adds nothing.
            PuzzleState pz;
            const std::string context =
                read_puzzle(m, &pz) ? puzzle_context_speech(pz) : std::string();
            std::string text = what.empty() ? "Overworld." : "Overworld. " + what;
            if (!context.empty()) text += " " + context;
            // Every exit on the map, nearest first. The announcements only name
            // the door the player is close to; asking to read the screen is the
            // moment to hear the whole room, which is what a sighted player gets
            // from one glance.
            NavState nv;
            if (read_nav(m, &nv)) {
                const std::string exits = nav_exits_line(nv);
                if (!exits.empty()) text += " " + exits;
            }
            return text;
        }
        case SceneKind::Battle: {
            const std::string field = battle_field_speech(m);
            if (field.empty()) return what.empty() ? "Battle." : "Battle. " + what;
            return "Battle. " + field + (what.empty() ? "" : " " + what);
        }
        case SceneKind::Bag: {
            // The cursor row is the whole answer; appending the generic surface
            // text would say the same item twice.
            const std::string here = bag_cursor_speech(m, true);
            if (here.empty()) return what.empty() ? "Bag." : "Bag. " + what;
            return "Bag. " + here;
        }
        case SceneKind::Party: {
            const std::string members = party_field_speech(m);
            if (members.empty()) return what.empty() ? "Party." : "Party. " + what;
            return "Party. " + members + (what.empty() ? "" : " " + what);
        }
        case SceneKind::Storage: {
            // The PC box grid is drawn by the storage system, not a menu/list,
            // so the read command fell through to "PC storage." while the
            // player was on a named box and a 30-slot grid. The same speech
            // that announces each cursor move answers the read instead.
            const std::string here = storage_speech(m);
            if (here.empty()) return "PC storage.";
            return "PC storage. " + here;
        }
        case SceneKind::Options:
            return options_speech(m);
        case SceneKind::TrainerCard:
            return trainer_card_speech(m);
        case SceneKind::Pokedex:
            return pokedex_speech(m);
        case SceneKind::Summary:
            return summary_speech(m);
        case SceneKind::TitleMenus:
            return what.empty() ? "Title and main menu." : "Main menu. " + what;
        case SceneKind::Boot:
            return "Starting Pokémon Emerald.";
        default: {
            const char* name = scene_speech_name(s.kind);
            if (!name || !name[0]) return what;
            return what.empty() ? std::string(name) + "." : std::string(name) + ". " + what;
        }
    }
}

// What the read command answers. Menus, lists and the bag are read whole - the
// player asked for the screen, not for the row the cursor happens to be on -
// and every other surface keeps the status wording (scene, position, battle HP,
// the selected move).
std::string screen_speech(const SceneState& s, const Mem& m) {
    // A prompt drawn over a message box is that box's answer, not the screen:
    // status_text leads with the printed question there.
    if (s.menu.live && !message_box_up(s, m)) return menu_all_speech(s.menu);
    if (s.kind == SceneKind::Bag) {
        const std::string bag = bag_all_speech(m);
        if (!bag.empty()) return "Bag. " + bag;
    }
    if (s.list.live) return list_all_speech(m, s.list);
    // The Mart asks its questions in the message window ("POTION? Certainly.
    // How many would you like?"), and the window it draws while it asks is not
    // a menu or a list, so the read key fell through to the bare scene name:
    // a player who asked what is on screen heard "Shop." instead of the
    // question the box is holding. The game's own last line is that question.
    if (s.kind == SceneKind::Shop && !s.list.live) {
        std::string what;
        item_speech(s, m, &what, true);
        // The question the box is holding, not the count it just drew.
        const std::string& lead = g_shop_question.empty() ? g_message : g_shop_question;
        if (!lead.empty()) return what.empty() ? lead : lead + " " + what;
        if (!what.empty()) return what;
    }
    return status_text(s, m);
}

// ── Scene/screen speech ──────────────────────────────────────────────────

const char* scene_speech_name(SceneKind kind) {
    switch (kind) {
        case SceneKind::Boot: return "Starting Pokémon Emerald";
        case SceneKind::TitleMenus: return "Title and main menu";
        case SceneKind::Overworld: return "Overworld";
        case SceneKind::Battle: return "Battle";
        case SceneKind::Bag: return "Bag";
        case SceneKind::Party: return "Party";
        case SceneKind::Summary: return "Summary";
        case SceneKind::Storage: return "PC storage";
        case SceneKind::Pokedex: return "Pokédex";
        case SceneKind::Naming: return "Name entry";
        case SceneKind::Shop: return "Shop";
        case SceneKind::Options: return "Options";
        case SceneKind::TrainerCard: return "Trainer card";
        case SceneKind::Pokenav: return "PokéNav";
        case SceneKind::EasyChat: return "Easy chat";
        case SceneKind::FlyMap: return "Fly map";
        case SceneKind::Contest: return "Contest";
        case SceneKind::Blender: return "Berry blender";
        case SceneKind::Slots: return "Slot machine";
        case SceneKind::Roulette: return "Roulette";
        case SceneKind::FactorySelect: return "Battle Factory";
        case SceneKind::PyramidBag: return "Pyramid bag";
        case SceneKind::FrontierPass: return "Frontier pass";
        case SceneKind::Mail: return "Mail";
        case SceneKind::Unknown:
        case SceneKind::Other: return "";
    }
    return "";
}

// A scene is announced when it becomes the screen the player is on, not every
// time the classifier flickers back to it: the title screen and the main menu
// share one kind, so an unnamed frame between them used to make the same line
// play twice. Only a *named* scene counts as having been left.
SceneKind g_announced_kind = SceneKind::Unknown;
bool g_announced_valid = false;
std::uint64_t g_kind_since = 0;   // frame the current scene kind first appeared

void announce_scene(SceneKind kind) {
    const char* name = scene_speech_name(kind);
    if (!name || !name[0]) return;
    if (g_announced_valid && g_announced_kind == kind) return;
    // Emerald runs the post-naming confirmation dialog and the intro movie under
    // the title-screen callback, so the classifier reports the title screen
    // while the professor is still talking. Announcing it there interrupted the
    // conversation with "Title and main menu."; the player has not gone back.
    if (kind == SceneKind::TitleMenus && g_announced_valid &&
        g_announced_kind == SceneKind::Naming)
        return;
    g_announced_kind = kind;
    g_announced_valid = true;
    say(std::string(name) + ".", true);
}

// ── Print capture ────────────────────────────────────────────────────────

// AddTextPrinter receives a whole string, often several lines at once: a Yes/No
// prompt arrives as "YES\nNO", the title menu as "NEW GAME\nOPTION". The lines
// are what the player reads as separate entries, so each one is its own label.
void add_label(std::uint32_t window, const std::string& text) {
    if (text.empty()) return;
    if (g_labels.window != static_cast<std::uint8_t>(window)) {
        g_labels_prev = std::move(g_labels);
        g_labels = LabelSet{};
        g_labels.window = static_cast<std::uint8_t>(window);
    }
    if (g_labels.labels.empty() || g_labels.labels.back() != text) g_labels.labels.push_back(text);
    if (g_labels.labels.size() > static_cast<std::size_t>(kMaxItems))
        g_labels.labels.erase(g_labels.labels.begin());
}

// The party screen prints its rows as separate pieces: nickname, level, gender
// glyph and the current HP followed by the slash that the max-HP piece continues
// (party_menu.c: DisplayPartyPokemonHP ends the string with CHAR_SLASH). Said as
// printed that is "AAAAAAAAAA 8 male 20/", which stops mid-thought. The row is
// rebuilt into one whole sentence from the party itself, so the player hears
// "AAAAAAAAAA, level 8, male, 20 out of 26 HP."
std::string party_box_line(const Mem& m, const std::string& text) {
    std::string gender;
    if (text.find("female") != std::string::npos) gender = "female";
    else if (text.find("male") != std::string::npos) gender = "male";
    if (gender.empty()) return {};   // not a party row (a prompt, a menu block)
    const int count = std::min<int>(6, m.u8(addr::gPlayerPartyCount));
    for (int i = 0; i < count; ++i) {
        const std::uint32_t mon = addr::gPlayerParty + static_cast<std::uint32_t>(i) * 0x64;
        const std::string name = decode(m, mon + 0x08, 10);
        if (name.empty() || text.rfind(name, 0) != 0) continue;
        const int level = m.u8(mon + 0x54);
        const int hp = m.u16(mon + 0x56);
        const int max_hp = m.u16(mon + 0x58);
        // Egg check: is_egg flag at offset 0x13 bit 2.
        const bool is_egg = (m.u8(mon + 0x13) & 0x04) != 0;
        if (is_egg) {
            // Eggs have no level/HP to report.
            return "EGG.";
        }
        if (max_hp <= 0) continue;
        char line[160];
        std::snprintf(line, sizeof(line), "%s, level %d, %s, %d out of %d HP%s.",
                      name.c_str(), level, gender.c_str(), hp, max_hp,
                      hp == 0 ? ", fainted" : "");
        return line;
    }
    return {};
}

// A block of short lines is how the game prints a menu's rows (the Start menu,
// the title menu, a Yes/No prompt). Prose keeps its own line lengths.
bool looks_like_menu_block(const PrintEvent& p) {
    if (p.lines.empty() || p.lines.size() > 16) return false;
    for (const std::string& line : p.lines) {
        if (line.size() > 24) return false;
        for (char c : line)
            if (c >= 'a' && c <= 'z') return false;
    }
    return true;
}

// ── Mart windows ─────────────────────────────────────────────────────────
//
// A shop's price column, its count box and its wallet are drawn as separate
// pieces and printed one piece per call, so the printer hands the layer a token
// stream rather than a sentence: "300 POTION 100 ANTIDOTE 200" for the price
// list, "times01" for the count (the charmap decoder spells the multiplication
// sign), "IN BAG: 0 300" for the bag/price box, "2700" for the wallet after a
// purchase. That is what a player heard in a Mart. Each piece is put back into
// the shape the game means: a row is "POTION, 300 yen", a count is "times 1",
// the bag box keeps its own label and names the second number, and a bare total
// is "2700 yen".

bool shop_number(const std::string& t) {
    if (t.empty()) return false;
    for (char c : t)
        if (c < '0' || c > '9') return false;
    return true;
}

// Strip the zero padding the count box prints ("times 01" -> "times 1").
std::string shop_count(std::string digits) {
    const std::size_t nz = digits.find_first_not_of('0');
    if (nz == std::string::npos) return "0";
    return digits.substr(nz);
}

std::vector<std::string> shop_words(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == ' ') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

// The block is a Mart window only if it holds no lower-case letters: the shop's
// dialogue ("Welcome! How may I serve you?") is prose and is left alone, and a
// sentence with a number in it must never be turned into a price row.
bool shop_block(const std::string& text) {
    for (unsigned char c : text)
        if (c >= 'a' && c <= 'z') return false;
    return true;
}

// A price printed without the name it belongs to. The Mart prints its columns
// in separate windows and the price column runs one row ahead of the name
// column, so the first block ends with the price of the row whose name comes in
// the next block: "POTION 300 ANTIDOTE 100 200" is two rows plus the third
// row's price (PARLYZ HEAL costs 200). Carrying that number into the next block
// is what turns the two prints into the list the game shows, with no invented
// prices and no orphan row.
std::string g_shop_carry_price;

std::string shop_message(const std::string& text) {
    if (text.empty()) return text;
    std::vector<std::string> w = shop_words(text);
    if (w.empty()) return text;
    // The count box prints a lower-case token ("times01": the charmap spells
    // the multiplication sign), so it can never pass the all-capitals gate that
    // guards the prose below. It is recognised first, and only when it really is
    // a count - the digits are required, not just the word.
    if ((w.size() == 1 || w.size() == 2) && w[0].compare(0, 5, "times") == 0) {
        std::string digits = w[0].size() > 5 ? w[0].substr(5) : std::string();
        if (digits.empty() && w.size() == 2 && shop_number(w[1])) digits = w[1];
        if (!digits.empty() && shop_number(digits))
            return "times " + shop_count(digits) + ".";
    }
    // Below here the shapes are the shop's own upper-case column layout; its
    // prose dialogue is left exactly as the game printed it.
    if (!shop_block(text)) return text;
    // The bag/price box prints its label and then the two numbers.
    if (w[0] == "IN" && w.size() >= 2 && w[1].compare(0, 3, "BAG") == 0) {
        std::vector<std::string> nums;
        for (const std::string& t : w)
            if (shop_number(t)) nums.push_back(t);
        std::string out = "In bag";
        if (!nums.empty()) out += " " + shop_count(nums[0]);
        if (nums.size() > 1) out += ", price " + shop_count(nums[1]);
        return out + ".";
    }
    // Split the block into name runs and numbers, then pair them by index. A
    // block with one number more than names gives that number to the next block
    // (the price column leads); a block with one name more than numbers takes
    // the carried number first.
    std::vector<std::string> names, prices;
    for (std::size_t i = 0; i < w.size();) {
        if (shop_number(w[i])) {
            prices.push_back(w[i]);
            ++i;
            continue;
        }
        std::string name = w[i];
        std::size_t j = i + 1;
        while (j < w.size() && !shop_number(w[j])) {
            name += " " + w[j];
            ++j;
        }
        names.push_back(name);
        i = j;
    }
    if (!g_shop_carry_price.empty()) {
        prices.insert(prices.begin(), g_shop_carry_price);
        g_shop_carry_price.clear();
    }
    std::string out;
    auto add = [&out](const std::string& phrase) {
        if (!out.empty()) out += ", ";
        out += phrase;
    };
    // A block that is only numbers is the wallet after a purchase ("2700"):
    // the game's own unit makes it a sentence.
    if (names.empty()) {
        if (prices.size() == 1) return shop_count(prices[0]) + " yen.";
        std::string bare;
        for (const std::string& n : prices) {
            if (!bare.empty()) bare += ", ";
            bare += shop_count(n) + " yen";
        }
        return bare + ".";
    }
    std::size_t paired = 0;
    for (; paired < names.size() && paired < prices.size(); ++paired)
        add(names[paired] + ", " + shop_count(prices[paired]) + " yen");
    if (paired < prices.size()) g_shop_carry_price = prices.back();
    for (; paired < names.size(); ++paired) add(names[paired]);
    if (!out.empty()) out += ".";
    return out.empty() ? text : out;
}

// A block that is only a count: "times1", "times 01".
bool is_count_token(const std::string& text) {
    const std::vector<std::string> w = shop_words(text);
    if (w.empty() || w.size() > 2) return false;
    if (w[0].compare(0, 5, "times") != 0) return false;
    std::string digits = w[0].size() > 5 ? w[0].substr(5) : std::string();
    if (digits.empty() && w.size() == 2) digits = w[1];
    return !digits.empty() && shop_number(digits);
}

// The BUY list is a ListMenu (third_party: src/shop.c builds it with
// sListMenuItems, totalItems = itemCount + 1 so the last row is CANCEL's name).
// For every row the game prints TWO pieces: the price, from
// BuyMenuPrintPriceInList (shop.c, the template's itemPrintFunc) and the name,
// from the list menu itself - and both go into the SAME window at the SAME y.
// That shared (window, y) is the row. Pairing on it is the game's own structure,
// not a guess at the token order: a number is only ever given to the name it was
// printed beside, and a number with no name beside it is spoken on its own
// rather than attached to a neighbour.
// A row's name line: letters, no lower case (item names print in capitals) and
// not the count box's "times01", which is lower case and sits beside a number.
bool shop_row_name(const std::string& text) {
    if (text.empty() || is_count_token(text)) return false;
    bool letter = false;
    for (unsigned char c : text) {
        if (c >= 'a' && c <= 'z') return false;
        if (c >= 'A' && c <= 'Z') letter = true;
    }
    return letter;
}

// Which window is the price list, decided from the block itself. A window is the
// list when at least two of its rows print a name and a number at the same y -
// the shape shop.c gives a list row. The money window prints one bare number and
// the count box prints a number beside "times01"; neither has that shape, so
// neither can be mistaken for a row.
std::uint32_t shop_price_window(const std::vector<PrintEvent>& events) {
    struct Row {
        std::uint32_t window;
        std::uint32_t y;
        bool name;
        bool price;
    };
    std::vector<Row> rows;
    for (const PrintEvent& p : events) {
        for (const std::string& line : p.lines) {
            if (line.empty()) continue;
            Row* row = nullptr;
            for (Row& r : rows)
                if (r.window == p.window && r.y == p.y) { row = &r; break; }
            if (!row) {
                rows.push_back({p.window, p.y, false, false});
                row = &rows.back();
            }
            if (shop_number(line)) row->price = true;
            else if (shop_row_name(line)) row->name = true;
        }
    }
    for (const Row& r : rows) {
        if (!r.name || !r.price) continue;
        int paired = 0;
        for (const Row& o : rows)
            if (o.window == r.window && o.name && o.price) ++paired;
        if (paired >= 2) return r.window;
    }
    return 0xFF;
}

// A row of the price list, kept across the frames its two halves arrive in.
// shop.c prints a row's price (BuyMenuPrintPriceInList) and its name (the list
// menu itself) into one window at one y, but the price column runs one row ahead
// of the name column, so the halves of a row can land in different frames. The
// (window, y) key is the game's own row; the halves are joined on it and on
// nothing else, so a number is never given to a name it was not printed beside.
struct ShopRowState {
    std::uint32_t window = 0xFF;
    std::uint32_t y = 0;
    std::string name;
    std::string price;
    std::uint64_t seen = 0;   // when the row first appeared
    bool said = false;
};
std::vector<ShopRowState> g_shop_rows;

// Rows that became whole since the last frame, in list order (the list prints
// top to bottom, so y is the row order). A row with a name and no number yet is
// held for a few frames - that is the price column trailing - and a number that
// never gets a name is spoken on its own rather than attached to a neighbour.
std::string shop_rows_merge(const std::vector<PrintEvent>& events, std::uint32_t window) {
    for (const PrintEvent& p : events) {
        if (p.window != window) continue;
        for (const std::string& line : p.lines) {
            if (line.empty() || is_count_token(line)) continue;
            auto it = g_shop_rows.begin();
            while (it != g_shop_rows.end() && !(it->window == window && it->y == p.y)) ++it;
            if (it == g_shop_rows.end()) {
                g_shop_rows.push_back(ShopRowState{window, p.y, {}, {}, g_frame, false});
                it = g_shop_rows.end() - 1;
            }
            if (shop_number(line)) {
                if (it->price.empty()) it->price = line;
            } else if (shop_row_name(line)) {
                if (it->name.empty()) it->name = line;
            }
        }
    }
    std::stable_sort(g_shop_rows.begin(), g_shop_rows.end(),
                     [](const ShopRowState& a, const ShopRowState& b) { return a.y < b.y; });
    std::string out;
    for (ShopRowState& r : g_shop_rows) {
        if (r.said || r.name.empty()) continue;
        if (r.price.empty() && g_frame < r.seen + 30) continue;   // name before its number
        if (!out.empty()) out += ", ";
        out += r.name;
        if (!r.price.empty()) out += ", " + shop_count(r.price) + " yen";
        r.said = true;
    }
    return out.empty() ? std::string() : out + ".";
}

// An unseen Pokédex entry: a three-digit number and a row of dashes.
bool is_dex_placeholder(const std::string& line) {
    bool dash = false;
    for (char c : line) {
        if (c == '-') { dash = true; continue; }
        if (c == ' ' || (c >= '0' && c <= '9')) continue;
        return false;
    }
    return dash;
}

// The window the shop's price list prints into. The list is created and drawn on
// one frame and the classifier calls it a list a frame or two later, so the id is
// kept once seen; it is a window number, not the row names, so a stale value can
// only mis-file a print, never invent a row.
std::uint32_t g_shop_list_window = 0xFF;

void consume_prints(const SceneState& s, const Mem& m) {
    if (g_prints.empty()) return;
    if (s.kind != SceneKind::Shop) {
        if (g_shop_list_window != 0xFF) g_shop_rows.clear();
        g_shop_list_window = 0xFF;
    } else {
        // The shape decides first: a window whose rows print a name and a number
        // at one y IS the price list, whether or not the classifier has called
        // the list live yet (it needs a frame or two, and the rows print on the
        // frame the list is built).
        const std::uint32_t detected = shop_price_window(g_prints);
        if (detected != 0xFF) g_shop_list_window = detected;
        else if (s.list.live && g_shop_list_window == 0xFF) g_shop_list_window = s.list.window;
    }
    std::vector<PrintEvent> shop_rows;
    // The naming screen draws its keyboard through the same printer. Those rows
    // are letters, not sentences, and the naming reader already says the key
    // under the cursor, so nothing printed while it is up is spoken as dialogue.
    if (s.kind == SceneKind::Naming || g_naming_live) { g_prints.clear(); return; }
    {
        NamingKey keyboard;
        if (naming_state(m, &keyboard)) { g_prints.clear(); return; }
    }
    // A count token is only a word when it stands alone. The bag prints the
    // "×1" glyph beside the item's description and the two arrive in one block
    // ("times1 Restores the HP of a POKéMON by 20 points."), so a block that also
    // carries prose drops the count line: the bag reader says the quantity in
    // words. A block that is only the count keeps it, which is the Mart's box.
    // The bag draws the count in the item window and the description in its own
    // box (windows 0 and 1), and this layer joins the block across windows, so
    // the count is dropped when the block also carries a sentence - the Mart's
    // box has no sentence in its block ("01", "300", "IN BAG 0 300"), so its
    // count keeps its own utterance.
    // The description arrives wrapped ("Restores the HP of\na POKéMON by\n20
    // points."), so the whole printed string is measured, not one line of it.
    bool block_has_sentence = false;
    for (const PrintEvent& p : g_prints) {
        if (p.text.size() > 24) block_has_sentence = true;
        if (block_has_sentence) break;
    }
    std::string message;
    bool menu_run = false;   // the previous print was a short all-caps block
    std::vector<PrintEvent> later;
    for (const PrintEvent& p : g_prints) {
        if (p.text.empty()) continue;
        // A menu prints its labels on the frame it is built; the classifier sees
        // the live menu on the next frame. One frame of patience is what turns a
        // printed "YES\nNO" from dialogue into that menu's two labels.
        // A menu prints its rows on the frame it is built, and the classifier
        // needs several frames before it calls that window a menu. Two frames
        // was not enough on the Start menu's first open: the rows had already
        // been filed as dialogue, so the menu said "Option 1 of 5". A block of
        // short all-capital lines waits longer for the verdict; prose does not.
        const std::uint64_t patience = looks_like_menu_block(p) ? 12 : 2;
        if (g_frame < p.frame + patience) { later.push_back(p); continue; }
        if (s.kind == SceneKind::Shop && g_shop_list_window != 0xFF &&
            p.window == g_shop_list_window) {
            shop_rows.push_back(p);   // the price list's own rows, paired below
            continue;
        }
        if (window_is_list(s, p.window)) continue;   // names come from ListMenu
        if (s.menu.live && s.menu.window != p.window && p.lines.size() >= 2 &&
            looks_like_menu_block(p) && menu_label(s.menu, s.menu.min).empty()) {
            // The rows of the live menu arrived in another window (a reopen that
            // allocated a new one, or a prompt drawn into the message window).
            // A short all-caps block while the menu still has no rows of its own
            // is that menu's rows; file them under the menu's window so the
            // cursor can name them instead of counting "Option N of M".
            for (const std::string& line : p.lines) {
                if (!line.empty() && !emerald::accessibility::is_hp_readout(line))
                    add_label(s.menu.window, line);
            }
            continue;
        }
        if (window_holds_labels(s, p.window)) {
            // A menu redraws every entry whenever the cursor moves, so the same
            // block is printed again and again. Appending each copy left the
            // list holding one copy per redraw; once it passed kMaxItems the
            // front was trimmed away and every slot pointed at an older copy, or
            // past the end ("Option 5 of 8" where a name belongs). A block whose
            // first entry is already the first label IS that redraw: restart the
            // window's list instead of growing it.
            const std::string* first = nullptr;
            for (const std::string& line : p.lines) {
                if (line.empty() || emerald::accessibility::is_hp_readout(line)) continue;
                first = &line;
                break;
            }
            if (first && g_labels.window == static_cast<std::uint8_t>(p.window) &&
                g_labels.labels.size() > 1 && *first == g_labels.labels.front())
                g_labels.labels.clear();
            for (const std::string& line : p.lines) {
                // A health box repaints its numbers through the same printer while
                // the bar animates, so a single potion prints "23/", "/24", ...
                // "28/" and each one was announced as a menu entry. Digits and
                // slashes are a readout, not something to move a cursor onto:
                // the healed total is spoken by the party line and by the game's
                // own "HP was restored" sentence. Money is all digits with no
                // slash and is left alone.
                if (!emerald::accessibility::is_hp_readout(line)) add_label(p.window, line);
            }
            continue;
        }
        // Battle narration lives in the message window (B_WIN_MSG = 0). Other
        // battle windows hold healthbox and level readouts that repaint as
        // numbers animate, so they are never narrated as dialogue.
        if (s.battle.active && p.window != 0) continue;
        if (!g_speak_text || g_verbosity < 1) continue;
        // A block of short all-capital lines is a menu the game drew itself
        // (the title screen's "NEW GAME" / "OPTION"); read it as a list so the
        // voice does not run the entries together into one phrase. Anything
        // else is prose and keeps ordinary spaces.
        bool menu_block = !p.lines.empty();
        for (const std::string& line : p.lines) {
            if (line.size() > 24) menu_block = false;
            for (char c : line) {
                // Words only: a battle healthbox ("5 17/ 20 TORCHIC") or a
                // Pokédex readout has digits and punctuation and is prose.
                const bool word = (c >= 'A' && c <= 'Z') || c == ' ' || c == '.' ||
                                  c == '!' || c == '?';
                if (!word) menu_block = false;
            }
        }
        bool first_line = true;
        for (const std::string& line : p.lines) {
            if (line.empty()) continue;
            // A Pokédex entry nobody has seen is drawn as a number and a row of
            // dashes. Spoken, that is a token stream that pushes the entry the
            // player is actually on out of the way ("002 ---------- 003"), and
            // the dex reader names the entry under the cursor from the list
            // itself. A placeholder row says nothing a player can use, so it is
            // not spoken - without inventing a replacement phrase for it.
            if (s.kind == SceneKind::Pokedex && is_dex_placeholder(line)) continue;
            // The bag prints the "×1" glyph and the item description into one
            // window, so the join below fused them into "times1 Restores the HP
            // of a POKéMON by 20 points." The bag reader already says the count
            // in words ("POTION, 1 of 1, 1 in the bag"), so this fragment is
            // dropped rather than spoken twice.
            if (is_count_token(line) && block_has_sentence) continue;
            if (line.size() == 1 && !std::isalnum(static_cast<unsigned char>(line[0])))
                continue;   // stray cursor glyphs
            if (!message.empty())
                message += (menu_block && (!first_line || menu_run)) ? ", " : " ";
            message += line;
            first_line = false;
        }
        menu_run = menu_block;
    }
    g_prints.swap(later);
    if (s.kind == SceneKind::Shop && !shop_rows.empty() && g_shop_list_window != 0xFF) {
        const std::string rows = shop_rows_merge(shop_rows, g_shop_list_window);
        if (!rows.empty()) message = message.empty() ? rows : message + " " + rows;
    }
    if (message.empty()) return;
    // A party row is spoken as one sentence once its HP stops moving (see
    // party_box_line and the settle check in watch()). This is matched on the row
    // itself, not on the scene: the box prints on the frame the screen opens,
    // before the classifier has had the frames it needs to call it a party menu.
    {
        std::string row = party_box_line(m, message);
        if (!row.empty()) {
            g_party_pending = row;
            g_party_pending_at = g_frame;
            return;
        }
    }
    // A health box repaints its numbers through this printer while the bar
    // animates, so healing prints "23/", "/24" ... "28/" and each fragment was
    // spoken as its own sentence. Digits and slashes are a readout: the game
    // says "HP was restored by N points" itself and the party line gives the
    // total. Money is digits with no slash and is left alone.
    if (emerald::accessibility::is_hp_readout(message)) return;
    // The charmap spells the multiplication sign, so every window that prints a
    // count (the Mart's box, the bag's item row) hands the layer "times1". A
    // block that is *only* that token is a count wherever it appears, and it is
    // rewritten here before the shop's own gate - the same bug was fixed in the
    // Mart and then heard again in the Bag, which is how it got here.
    if (is_count_token(message)) message = shop_message(message);
    if (s.kind == SceneKind::Shop) {
        message = shop_message(message);
        if (message.find('?') != std::string::npos) g_shop_question = message;
    }
    if (message == g_message) return;
    g_message = message;
    say(message, false);
    // Printed text is how an interaction reports success.
    note_game_text();
}

// Dialogue fallback: the printer entry hook needs a code-generation entry
// guard (see variants/emerald/game.toml); when that guard is absent the hook can
// never run. The game's own message buffer and text printers are always readable,
// so the same sentences are picked up by polling them: while a message box is up
// the box's whole string is already in gStringVar4, before the typewriter draws
// it. Read-only, and it speaks each distinct string once.
void poll_message_text(const SceneState& s, const Mem& m) {
    if (!g_speak_text || g_verbosity < 1) return;
    // The printer entry hook is one call site with a code-generation entry
    // guard: when that guard is not taken, or when a message is printed through
    // another printer, no event is queued at all. Switching this poll off for
    // the rest of the session the first time the hook ever fired (which is what
    // `g_prints_seen > 0` used to do) lost every such message - the reported
    // "the printer doesn't catch everything". Poll instead as a backstop,
    // but only once the hook has been quiet long enough that it cannot already
    // have spoken this text (gStringVar4 still holds the last box's string, so
    // an early poll would repeat it after every battle message).
    if (g_prints_seen > 0 && g_frame - g_last_print_frame < 60) return;
    if (s.kind == SceneKind::Unknown || s.kind == SceneKind::Naming) return;

    // A menu's rows are labels, not prose: the label path reads them, and
    // polling them here would say each row twice.
    if (s.menu.live || s.list.live) return;
    bool visible = false;
    if (!s.battle.active && m.u8(addr::sFieldMessageBoxMode) != 0) visible = true;
    if (!visible) {
        for (std::uint32_t i = 0; i < 32; ++i) {
            const std::uint32_t p = addr::sTextPrinters +
                i * emerald::guest::off::kTextPrinterSize;
            if (m.u8(p + emerald::guest::off::kTextPrinterActive) == 0) continue;
            // In a battle every window except the message window is a health
            // box; outside one, any active printer is text someone is reading.
            // Restricting the fallback to window 0 left the intro's pages to
            // the printer hook alone, which is how part of the professor's
            // speech went unspoken.
            if (s.battle.active && m.u8(p + emerald::guest::off::kTextPrinterWindow) != 0)
                continue;
            visible = true;
            break;
        }
    }
    if (!visible) return;

    // Scripts expand into gStringVar4 (1000 bytes, string_util.h), but battle
    // narration goes through BattleStringExpandPlaceholdersToDisplayedString
    // into gDisplayedStringBattle (300 bytes, battle.h) and from there into
    // BattlePutTextOnWindow. Reading gStringVar4 in a battle therefore spoke the
    // last field sentence, or nothing, whenever the entry hook had not fired.
    // max_len counts bytes, not characters: the old 500-byte read cut the
    // intro's long page in half even after the printer probe was widened, so
    // the whole script buffer is read on the field path.
    const bool battle = s.battle.active;
    std::string text = battle
        ? decode(m, addr::gDisplayedStringBattle, 300)
        : decode(m, addr::gStringVar4, 1000);
    while (!text.empty() && text.back() == ' ') text.pop_back();
    // The count box is caught by this poll, not by the printer hook (it is a
    // window of its own), so the Mart's shape fix has to run here too: without
    // it the box still said "times01" after the price and bag lines were fixed.
    if (s.kind == SceneKind::Shop) text = shop_message(text);
    if (text.size() < 2) return;
    if (text == g_message) return;
    g_message = text;
    say(text, false);
    note_game_text();
}

// ── Talking to the game (accessibility actions) ──────────────────────────

int battle_cursor(const emerald::touch::BattleState& b) {
    switch (b.control) {
        case BattleControl::Action:
        case BattleControl::SafariAction: return b.action_cursor;
        case BattleControl::Move: return b.move_cursor;
        case BattleControl::Target:
        case BattleControl::YesNo:
        case BattleControl::MoveSwitch: return b.target_cursor;
        default: return -9999;
    }
}

int surface_cursor(const SceneState& s) {
    if (s.menu.live) return s.menu.cursor;
    if (s.list.live) return list_index(s.list);
    if (s.battle.active) return battle_cursor(s.battle);
    return -9999;
}

int surface_count(const SceneState& s, const Mem& m) {
    if (s.menu.live) return s.menu.max - s.menu.min + 1;
    if (s.list.live) return s.list.total;
    if (s.battle.active) {
        if (s.battle.control == BattleControl::Move)
            return std::max(1, static_cast<int>(s.battle.moves));
        if (s.battle.control == BattleControl::YesNo) return 2;
        if (s.battle.control == BattleControl::MoveSwitch)
            return std::max(1, static_cast<int>(s.battle.moves));
        if (s.battle.control == BattleControl::Target)
            return std::min<int>(4, m.u8(addr::gBattlersCount));
    }
    return 0;
}

std::uint16_t step_key(const SceneState& s, int current, int target) {
    using namespace gbarecomp;
    if (s.menu.live) {
        const MenuState& menu = s.menu;
        if (menu.grid && menu.columns > 0) {
            if (current / menu.columns != target / menu.columns)
                return target / menu.columns < current / menu.columns ? kGbaKeyUp : kGbaKeyDown;
            return target % menu.columns < current % menu.columns ? kGbaKeyLeft : kGbaKeyRight;
        }
        return target < current ? kGbaKeyUp : kGbaKeyDown;
    }
    if (s.list.live) return target < current ? kGbaKeyUp : kGbaKeyDown;
    if (s.battle.active) {
        if (s.battle.control == BattleControl::Action ||
            s.battle.control == BattleControl::SafariAction ||
            s.battle.control == BattleControl::Move ||
            s.battle.control == BattleControl::MoveSwitch) {
            if ((current & 1) != (target & 1)) return (target & 1) ? kGbaKeyRight : kGbaKeyLeft;
            if ((current & 2) != (target & 2)) return (target & 2) ? kGbaKeyDown : kGbaKeyUp;
            return 0;
        }
        if (s.battle.control == BattleControl::Target) return kGbaKeyRight;
        return target < current ? kGbaKeyUp : kGbaKeyDown;
    }
    return 0;
}

void start_nav(const SceneState& s, const Mem& m, int target) {
    const int count = surface_count(s, m);
    if (count <= 0) return;
    g_nav.active = true;
    g_nav.target = std::max(0, std::min(count - 1, target));
    g_nav.surface = surface_key(s);
    g_nav.last = -9999;
    g_nav.stuck = 0;
}

void nav_frame(Core& c, const SceneState& s) {
    if (!g_nav.active) return;
    if (surface_key(s) != g_nav.surface) {
        g_nav.active = false;
        return;
    }
    const int current = surface_cursor(s);
    if (current < -1000) {
        g_nav.active = false;
        return;
    }
    if (current == g_nav.target) {
        if (c.synth.idle()) c.synth.tap(k::kGbaKeyA, 2, 2);
        g_nav.active = false;
        return;
    }
    g_nav.stuck = current == g_nav.last ? g_nav.stuck + 1 : 0;
    g_nav.last = current;
    if (g_nav.stuck > 6) {
        g_nav.active = false;
        return;
    }
    const std::uint16_t key = step_key(s, current, g_nav.target);
    if (!key) {
        g_nav.active = false;
        return;
    }
    if (c.synth.idle()) c.synth.tap(key, 1, 2);
}

// A pad direction means two different things depending on where you are.
// In a menu it nudges the cursor one place. In the field the game latches a
// walk from a *held* key and ignores a one-frame tap (it only turns you in
// place), so a pad direction there is a step request: hold long enough for one
// tile, then release. That is also what a blind player expects from a swipe --
// one gesture, one tile.
//
// A one-frame menu tap is not enough either: Emerald samples the pad once per
// frame and drops a press that lands between two samples of the same key, so a
// short tap moved nothing in the battle menu and a doubled battle loop could
// sit on a move it never selected. Four frames is one poll plus margin, and
// still far short of the menu's own auto-repeat, so one action is one place.
constexpr int kMenuPressFrames = 4;
constexpr int kStepPressFrames = 16;
// A step that begins by turning spends the turn before it can walk: holding
// only long enough for the walk left the player facing the right way and still
// standing on the same tile (the pad "did nothing" on every change of
// direction). Emerald's turn is ~8 frames, so a step that starts facing the
// wrong way needs the turn plus the walk.
constexpr int kStepTurnFrames = 24;
constexpr int kStepReleaseFrames = 8;

bool field_step_scene(const SceneState& s) {
    return s.kind == SceneKind::Overworld && !s.menu.live && !s.list.live;
}

// How long to hold a pad direction for exactly one tile in the field.
int step_press_for(const Mem& m, bool step, int base, int want_facing) {
    if (!step) return base;
    const int id = m.u8(addr::gPlayerAvatar + 5);
    if (id >= 16) return base;
    const int facing = m.u8(addr::gObjectEvents + id * 0x24 + 0x18) & 0x0F;
    return facing == want_facing ? base : kStepTurnFrames;
}

void consume_actions(Core& c, const SceneState& s, const Mem& m) {
    std::deque<QueuedAction> queued;
    {
        std::lock_guard<std::mutex> lk(g_action_m);
        queued.swap(g_actions);
    }
    const bool step = field_step_scene(s);
    const int dir_press = step ? kStepPressFrames : kMenuPressFrames;
    const int dir_release = step ? kStepReleaseFrames : 2;
    for (const QueuedAction& q : queued) {
        const int raw = q.action;
        const int arg = q.arg;
        // A press queued during a cutscene used to be replayed seconds later:
        // the keyboard felt laggy and a queued A could walk or talk long after
        // the key was released. An action older than half a second is dropped.
        if (g_tick > q.tick + 30) continue;
        // A press is the player moving on. Stopping the voice here is what makes
        // dialogue and menus playable: without it, every line the game printed
        // stayed queued in front of the one the press was asking for, and a
        // player mashing A through a conversation heard it several presses
        // behind. Ports that read on demand never hit this; this layer speaks
        // every printed line, so the flush has to come from the press itself.
        if (g_stop_fn) g_stop_fn();
        // Only a press that can start an interaction is an interaction. A/B
        // pushed to advance a line or close a menu printed nothing, and each
        // one fired an "interaction failed" cue: 75 of them in one short
        // session. Expecting text only where text can start keeps the cues
        // meaningful.
        if (field_step_scene(s) && !s.text.dialogue_box &&
            m.u8(addr::sFieldMessageBoxMode) == 0)
            note_action(raw);   // A/B start an interaction; text resolves it
        const Action action = static_cast<Action>(raw);
        // A click per cursor step, the way Pokemon Access plays indicator.wav on
        // a menu move. The game has its own blip, but on a phone it sits under
        // the music; this one rides the cue stream, and it says "the press
        // landed" before the row is named.
        if (s.menu.live || s.list.live) {
            switch (action) {
                case Action::Up:
                case Action::Down:
                case Action::Left:
                case Action::Right:
                case Action::NextItem:
                case Action::PrevItem:
                case Action::Start:
                    play_cue(Cue::MenuClick, nullptr);
                    break;
                default:
                    break;
            }
        }
        switch (action) {
            case Action::Up:
                c.synth.tap(k::kGbaKeyUp, step_press_for(m, step, dir_press, 2), dir_release);
                break;
            case Action::Down:
                c.synth.tap(k::kGbaKeyDown, step_press_for(m, step, dir_press, 1), dir_release);
                break;
            case Action::Left:
                c.synth.tap(k::kGbaKeyLeft, step_press_for(m, step, dir_press, 3), dir_release);
                break;
            case Action::Right:
                c.synth.tap(k::kGbaKeyRight, step_press_for(m, step, dir_press, 4), dir_release);
                break;
            // In the field these have to be held like a direction. A two-frame
            // tap that starts between two samples of the pad was dropped: standing
            // on the tile in front of the Petalburg nurse, "Object here. Press A."
            // followed by A produced no dialogue at all. Sixteen frames is one
            // step press, and the game only acts on the leading edge, so a tap
            // this long still means one interaction.
            case Action::Confirm:
                c.synth.tap(k::kGbaKeyA, step ? kStepPressFrames : kMenuPressFrames, 2);
                break;
            case Action::Cancel:
                c.synth.tap(k::kGbaKeyB, step ? kStepPressFrames : kMenuPressFrames, 2);
                break;
            case Action::Start:
                c.synth.tap(k::kGbaKeyStart, step ? kStepPressFrames : kMenuPressFrames, 2);
                break;
            case Action::SelectKey:
                c.synth.tap(k::kGbaKeySelect, step ? kStepPressFrames : kMenuPressFrames, 2);
                break;
            case Action::SelectItem: start_nav(s, m, arg); break;
            case Action::NextItem: c.synth.tap(k::kGbaKeyDown, kMenuPressFrames, 2); break;
            case Action::PrevItem: c.synth.tap(k::kGbaKeyUp, kMenuPressFrames, 2); break;
            case Action::ReadStatus: {
                // Scene + selection, plus every entry when the screen is a
                // menu, a list or the bag (screen_speech), and the text the
                // game last printed when there is no surface to read
                // (dialogue, cutscene lines): the message is the useful thing
                // to hear again at a prompt.
                std::string text = screen_speech(s, m);
                if (surface_count(s, m) <= 0 && message_box_up(s, m) &&
                    !g_message.empty()) {
                    if (!text.empty()) text += ' ';
                    text += g_message;
                }
                g_pending_item = false;
                say(text, true);
                break;
            }
            case Action::Repeat:
                if (!g_last_spoken.empty()) say(g_last_spoken, true);
                break;
            case Action::SaveState:
                begin_state_op(true, arg > 0 ? arg : g_state_slot);
                break;
            case Action::LoadState:
                begin_state_op(false, arg > 0 ? arg : g_state_slot);
                break;
            case Action::NextStateSlot:
                g_state_slot = next_state_slot(g_state_slot);
                say(slot_sheet_after_slot_speech(g_state_slot), true);
                break;
            case Action::StateMenu:
                if (g_state_menu)
                    close_state_menu("Closed.");
                else
                    open_state_menu();
                break;
            case Action::StopSpeech:
                g_nav.active = false;
                if (g_stop_fn) g_stop_fn();
                break;
        }
    }
    nav_frame(c, s);
}

// ── Frame ────────────────────────────────────────────────────────────────

void watch(const SceneState& s, const Mem& m) {
    // Surface change: the captured labels belong to the previous menu.
    const std::uint32_t surface = surface_key(s);
    g_surface_changed = surface != g_surface;
    if (g_surface_changed) {
        g_surface = surface;
        g_labels_prev = std::move(g_labels);
        g_labels = LabelSet{};
        g_pending_item = false;
    }

    // The screen name leads, then the text it printed this frame. A scene is
    // announced once it has *held* for a moment: the classifier briefly reports
    // the title screen between the naming screen and the intro's confirmation
    // dialog, which used to announce "Title and main menu" in the middle of a
    // conversation. Real screens last far longer than this window.
    constexpr std::uint64_t kSceneStableFrames = 24;
    if (!g_had_scene || s.kind != g_kind) {
        g_had_scene = true;
        g_kind = s.kind;
        g_kind_since = g_frame;
        g_kind_announced = false;
    }
    if (g_frame - g_kind_since >= kSceneStableFrames) {
        announce_scene(s.kind);
        g_kind_announced = true;
    }

    consume_prints(s, m);
    poll_message_text(s, m);

    // Speak a held party row only after the HP stops changing, so the animated
    // bar produces one sentence rather than one per step - and only after the
    // screen has been named. The row prints on the frame the screen opens, while
    // the classifier needs more frames than that to know it is the party menu, so
    // without this wait the row arrived before "Party.". The cap keeps a
    // flickering classifier from holding the line forever.
    if (!g_party_pending.empty() && g_frame - g_party_pending_at >= 12 &&
        (g_kind_announced || g_frame - g_party_pending_at >= 90)) {
        if (g_party_pending != g_message) {
            g_message = g_party_pending;
            say(g_party_pending, false);
        }
        g_party_pending.clear();
    }

    // A battle starting is announced by the game itself — the encounter
    // effect and the battle music — so the layer adds nothing there, exactly as
    // it adds nothing when Emerald plays its own menu and cursor sounds.

    // Menus (Start menu, script multichoice, Yes/No, context menus).
    //
    // Every navigation line interrupts. A cursor move makes the previous row
    // stale, so queueing it behind the row still being spoken is what left the
    // menus a second behind the pad and made a fast scroll sound like a
    // backlog: the answer is only useful while the row is under the cursor.
    if (s.menu.live) {
        const bool opened = !g_menu_live || s.menu.window != g_menu_window || g_surface_changed;
        if (opened) {
            g_menu_live = true;
            g_menu_window = s.menu.window;
            std::string text;
            if (!item_speech(s, m, &text)) {
                g_pending_item = true;
                g_pending_deadline = static_cast<int>(g_frame) + 20;
            } else if (menu_row_is_new(text)) {
                say(text, true);
                g_menu_said = text;
                g_menu_question = g_message;
                g_menu_said_frame = g_frame;
            }
            g_menu_cursor = s.menu.cursor;
        } else if (s.menu.cursor != g_menu_cursor) {
            std::string text;
            // Navigating over an unlabelled row used to speak the "Option N of M"
            // placeholder straight away, so every cursor move on a menu whose
            // rows had not been captured yet said "Option 2 of 2" instead of the
            // row. Defer like the open path: the rows are printed on the frame
            // the menu is built and captured a few frames later.
            if (!item_speech(s, m, &text, true)) {
                g_pending_item = true;
                g_pending_deadline = static_cast<int>(g_frame) + 20;
            } else if (menu_row_is_new(text)) {
                say(text, true);
                g_menu_said = text;
                g_menu_question = g_message;
                g_menu_said_frame = g_frame;
            }
        }
        g_menu_cursor = s.menu.cursor;
    } else {
        g_menu_live = false;
        g_menu_window = 0xFF;
        g_menu_cursor = -9999;
    }

    // List menus (bag, shops, PC lists).
    if (s.list.live) {
        const int index = list_index(s.list);
        const bool opened = !g_list_live || s.list.task != g_list_task || g_surface_changed;
        if (opened) {
            g_list_live = true;
            g_list_task = s.list.task;
            std::string text;
            item_speech(s, m, &text, true);
            if (!text.empty() && !row_already_said(text) &&
                g_frame - g_list_opened_frame >= kListQuietFrames) {
                say(text, true);
                note_row_said(text);
                g_list_opened_frame = g_frame;
            }
        } else if (index != g_list_index) {
            std::string text;
            item_speech(s, m, &text, true);
            if (!text.empty() && !row_already_said(text)) {
                say(text, true);
                note_row_said(text);
            }
        }
        g_list_index = index;
    } else {
        g_list_live = false;
        g_list_task = 0xFF;
        g_list_index = -9999;
    }

    // A trainer battle gets its own cue. The nav layer cued a trainer who
    // *sights* the player, but a battle that began from a script's own
    // challenge (a rival waiting on the route) announced the turn in speech
    // only, so an earcon that means "trainer" never sounded at the moment it
    // matters. The game's own sentence still carries the name.
    if (s.battle.active && !g_battle_seen) {
        // BATTLE_TYPE_TRAINER (include/constants/battle.h)
        constexpr std::uint32_t kBattleTypeTrainer = 1u << 3;
        const bool trainer = (s.battle.type_flags & kBattleTypeTrainer) != 0;
        // The battle was marked seen even when the cue layer refused the earcon
        // (a door or a map line 200 ms earlier), so that one sound was lost for
        // the whole battle. Retry for one gap window. A refusal that outlasts
        // it is the Trainer cooldown, which means the approach cue itself just
        // sounded, so the moment was not silent after all.
        const bool played = trainer
            ? emerald::accessibility::play_cue(emerald::accessibility::Cue::Trainer, nullptr)
            : true;
        if (played) {
            g_battle_seen = true;
            g_battle_retry = 0;
        } else if (g_battle_retry == 0) {
            g_battle_retry = 15;
        } else if (--g_battle_retry == 0) {
            g_battle_seen = true;
        }
    } else if (!s.battle.active && g_battle_seen) {
        g_battle_seen = false;
        g_battle_retry = 0;
    }

    // Battle input menus.
    if (s.battle.active && s.battle.control != BattleControl::None) {
        const int cursor = battle_cursor(s.battle);
        const bool opened = s.battle.control != g_control || g_surface_changed;
        if (opened) {
            g_control = s.battle.control;
            std::string text;
            item_speech(s, m, &text, true);
            if (!text.empty()) say(text, true);
        } else if (cursor != g_battle_cursor) {
            std::string text;
            item_speech(s, m, &text, true);
            if (!text.empty()) say(text, true);
        }
        g_battle_cursor = cursor;
    } else {
        g_control = BattleControl::None;
        g_battle_cursor = -9999;
    }

    // Name entry: its keyboard is not an sMenu or ListMenu, so it is read from
    // the screen's own tables and cursor. The player steers it with the pad as
    // a sighted player does; every move says where the cursor landed.
    if (s.kind == SceneKind::Naming) {
        NamingKey key;
        if (naming_state(m, &key)) {
            const std::string typed = naming_typed(m);
            const bool first = !g_naming_live || g_surface_changed;
            if (first) {
                // The screen's own keys, said once: Select swaps the page, B
                // deletes, Start finishes. They are still the game's keys; the
                // reader only names them.
                say(naming_page_name(key.page) + ". " + naming_speech(key, typed) +
                        " Select changes the page, B deletes, Start finishes.", true);
            } else if (key.page != g_naming_page) {
                say(naming_page_name(key.page) + ". " + naming_speech(key, typed), true);
            } else if (key.row != g_naming_row || key.column != g_naming_column ||
                       key.button != g_naming_button) {
                say(naming_char_speech(key.key), true);
            } else if (typed != g_naming_typed) {
                say(typed.empty() ? "Name cleared." : "Name: " + typed, false);
            }
            g_naming_live = true;
            g_naming_page = key.page;
            g_naming_row = key.row;
            g_naming_column = key.column;
            g_naming_button = key.button;
            g_naming_typed = typed;
        } else {
            g_naming_live = false;
        }
    } else {
        g_naming_live = false;
        g_naming_page = -1;
        g_naming_row = -9999;
        g_naming_column = -9999;
        g_naming_button = false;
        g_naming_typed.clear();
    }

    // The bag: its rows are drawn by the bag menu, so there is no menu cursor to
    // follow. Its pocket and cursor are in gBagPosition, and every change of
    // either is a row the player just moved to.
    if (s.kind == SceneKind::Bag && !s.menu.live && !s.list.live) {
        const int pocket = bag_pocket(m);
        const int cursor = bag_cursor(m, pocket);
        const int row = pocket < 0 ? -1 : (pocket << 16) | (cursor & 0xFFFF);
        if (row != g_bag_row) {
            const bool pocket_changed = g_bag_row < 0 || (g_bag_row >> 16) != pocket;
            g_bag_row = row;
            const std::string text = bag_cursor_speech(m, pocket_changed);
            if (!text.empty()) say(text, true);
        }
    } else {
        g_bag_row = -1;
    }

    // The PC box grid: no ListMenu, so the cursor comes from the storage system
    // and every move over a slot is spoken, empty or not.
    if (s.kind == SceneKind::Storage) {
        const std::uint32_t store = m.u32(kStoragePtr);
        const int row = (store >= 0x02000000u && store <= 0x0203FFFFu)
            ? (m.u8(store) << 16) | (m.u8(kStorageCursorArea) << 8) | m.u8(kStorageCursorPos)
            : -1;
        if (row != g_storage_row) {
            g_storage_row = row;
            const std::string text = storage_speech(m);
            if (!text.empty()) say(text, true);
        }
    } else {
        g_storage_row = -1;
    }

    // A menu opened before its labels were captured: retry briefly.
    if (g_pending_item) {
        std::string text;
        const bool named = item_speech(s, m, &text, true);
        const bool due = static_cast<int>(g_frame) >= g_pending_deadline;
        if (!text.empty() && (named || due)) {
            g_pending_item = false;
            // The same rule as the live menu: a prompt redrawn around every
            // press re-announces its row otherwise.
            const bool fresh = menu_row_is_new(text);
            if (fresh && !row_already_said(text)) {
                say(text, true);
                note_row_said(text);
                if (s.menu.live) {
                    g_menu_said = text;
                    g_menu_question = g_message;
                    g_menu_said_frame = g_frame;
                }
            }
        } else if (due) {
            g_pending_item = false;
        }
    }

}

// ── Spoken settings (read from the mod's own options) ────────────────────

// The three options the launcher and the Mods menu edit. The layer keeps its
// own copy so a change is audible in the running session, and
// activate_from_options() reads the persisted values at start-up, so every
// place that edits them edits one setting rather than several.
//
// There is no pad path on purpose: settings are changed on the launcher (before
// play) or in the game's own Mods menu, never by a button combination pressed
// during play, so the pad cannot change how the game talks by accident.
SpokenSettings g_settings;

// Host key state only, once per guest frame: a hotkey fires once per press, so
// holding a shoulder button does not repeat speech. The state is the pad's own
// keyinput, before synthesis, so touch gestures and the touch policy never
// trigger it. emerald_hotkeys.h owns the decoding, including the staggered
// presses of a real pad (stop button then read stops, repeat alone repeats),
// and the binds themselves come from the options below, so any command can
// move to another button or be switched off.
HotkeyTracker g_hotkeys;

void apply_settings() {
    set_speak_game_text(g_settings.read_game_text);
    set_verbosity(g_settings.detail_everything ? 1 : 0);
    set_rate(rate_multiplier(g_settings.rate));
    HotkeyBinds binds;
    binds.read = g_settings.read_key;
    binds.repeat = g_settings.repeat_key;
    binds.stop = g_settings.stop_key;
    binds.save = g_settings.save_key;
    binds.load = g_settings.load_key;
    binds.next_slot = g_settings.next_slot_key;
    binds.state_menu = g_settings.state_menu_key;
    g_hotkeys.set_binds(binds);
}

// ── Controller hotkeys ───────────────────────────────────────────────────

// Android attaches the Java bridge before the SDL view exists, and a failed
// attach used to leave the whole run silent (say() can only log). Retry a few
// times, at most every two seconds, until both a speech sink and a cue sink are
// installed. The cue sink used to be outside this check: once speech attached,
// a missing Java cue class was never tried again and every cue was a log line
// for the rest of the session.
#if defined(__ANDROID__)
std::uint64_t g_last_sink_attempt = 0;
unsigned g_sink_attempts = 0;
#endif

void retry_speech_sink_if_needed() {
#if defined(__ANDROID__)
    if (g_speak_fn && cue_sink_installed()) return;
    if (g_sink_attempts >= 8) return;
    if (g_last_sink_attempt && g_frame - g_last_sink_attempt < 120) return;
    g_last_sink_attempt = g_frame;
    ++g_sink_attempts;
    install_platform_bridge();
    if (g_speak_fn && cue_sink_installed()) g_sink_attempts = 0;
#endif
}

void poll_hotkeys(std::uint16_t host, bool naming) {
    switch (g_hotkeys.poll(host, naming)) {
        case Hotkey::Read: push_action(Action::ReadStatus); break;
        case Hotkey::Repeat: push_action(Action::Repeat); break;
        case Hotkey::Stop: push_action(Action::StopSpeech); break;
        case Hotkey::SaveState: push_action(Action::SaveState, 0); break;
        case Hotkey::LoadState: push_action(Action::LoadState, 0); break;
        case Hotkey::NextSlot: push_action(Action::NextStateSlot); break;
        case Hotkey::StateMenu: push_action(Action::StateMenu); break;
        case Hotkey::None: break;
    }
}


}  // namespace

// ── Public interface ─────────────────────────────────────────────────────

std::string storage_box_speech() { return storage_speech(Mem::current()); }

// g_runtime_state_epoch when this layer last looked. The engine bumps it on a
// save-state load, a hard reset and an instance rebind; all three replace the
// machine these caches describe.
std::uint64_t g_seen_state_epoch = ~0ull;

// A restore is a discontinuity: the message on screen, the menu the cursor was
// on, the list task, the scene announcement and every cue cooldown belong to
// the state that was replaced. Without this, loading a slot while the same
// dialogue page is up kept `g_message` equal to it and the page was silently
// not spoken again, a restored menu that reused the old window id was treated
// as still open, and a cue that had just played suppressed the same cue in the
// newly loaded map. The text is re-read from the restored printers next frame;
// the scene is announced again once it has held.
void reset_after_restore() {
    g_prints.clear();
    g_prints_seen = 0;
    g_last_print_frame = 0;
    g_message.clear();
    g_last_spoken.clear();
    g_party_pending.clear();
    g_labels = LabelSet{};
    g_labels_prev = LabelSet{};
    g_menu_windows = 0;
    g_menu_live = false;
    g_menu_window = 0xFF;
    g_menu_cursor = -9999;
    g_menu_said.clear();
    g_menu_question.clear();
    g_menu_said_frame = 0;
    g_list_live = false;
    g_list_task = 0xFF;
    g_list_index = -9999;
    g_control = BattleControl::None;
    g_battle_cursor = -9999;
    g_naming_live = false;
    g_naming_page = -1;
    g_naming_row = -9999;
    g_naming_column = -9999;
    g_naming_button = false;
    g_naming_typed.clear();
    g_pending_item = false;
    g_pending_deadline = 0;
    g_bag_row = -1;
    g_storage_row = -1;
    g_nav.active = false;
    g_surface = 0xFFFFFFFFu;
    g_surface_changed = true;
    g_had_scene = false;
    g_kind = SceneKind::Unknown;
    g_kind_since = g_frame;
    g_kind_announced = false;
    g_announced_kind = SceneKind::Unknown;
    g_announced_valid = false;
    cues_reset();
}

const char* action_name(Action action) {
    switch (action) {
        case Action::Up: return "up";
        case Action::Down: return "down";
        case Action::Left: return "left";
        case Action::Right: return "right";
        case Action::Confirm: return "confirm";
        case Action::Cancel: return "cancel";
        case Action::Start: return "start";
        case Action::ReadStatus: return "read_status";
        case Action::Repeat: return "repeat";
        case Action::StopSpeech: return "stop";
        case Action::SelectItem: return "select";
        case Action::SelectKey: return "key_select";
        case Action::NextItem: return "next";
        case Action::PrevItem: return "prev";
        case Action::SaveState: return "save_state";
        case Action::LoadState: return "load_state";
        case Action::NextStateSlot: return "next_state_slot";
        case Action::StateMenu: return "state_menu";
    }
    return "unknown";
}

std::uint16_t input_frame(const gbarecomp::TouchFrameInfo* frame) {
    // The touch policy dereferences this pointer on its first line, so a null
    // frame must stop here. Passing it on was the opposite of a guard: it
    // turned a missing frame into a crash inside the touch layer.
    if (!frame) return 0;
    g_frame = frame->frame_count;
    ++g_tick;
    // A load/reset/rebind replaces the machine these caches describe. The
    // touch layer resets its own plans on the same epoch change; this layer has
    // to drop what it remembered about the old screen (see reset_after_restore).
    if (g_seen_state_epoch != g_runtime_state_epoch) {
        const bool restored = g_seen_state_epoch != ~0ull;
        g_seen_state_epoch = g_runtime_state_epoch;
        if (restored) reset_after_restore();
    }
    if (!g_enabled) {
        g_hotkeys.reset(frame->host_keyinput);
        g_prints.clear();
        return emerald::touch::input_frame(frame);
    }
    Core& c = emerald::touch::core();
    const SceneState& s = c.scene;
    // The spoken save-state sheet is opened by a tap in the top-left corner and
    // owns the gestures while it is up. It is handled *before* the touch policy:
    // the opening tap used to be routed into the game first, so opening the
    // sheet walked the player a tile or pressed A on the text it was covering,
    // and every tap while the sheet was up reached the game as well. While the
    // sheet owns input no synthesized key may be produced, and no gesture may
    // be consumed by a scene the player cannot see.
    const Mem m = Mem::current();
    if (g_state_menu) {
        state_menu_gestures(frame);
        // The sheet still needs the pad: on a keyboard-only host it is opened
        // with the State Menu hotkey, so that same hotkey has to close it. Only
        // gestures are withheld from the game; pad commands are deliberate.
        retry_speech_sink_if_needed();
        poll_hotkeys(frame->host_keyinput, s.kind == SceneKind::Naming);
        consume_actions(c, s, m);
        poll_state_op();
        return 0;
    }
    if (state_menu_allowed(s) && corner_tap(frame) && open_state_menu()) return 0;
    const std::uint16_t keys = emerald::touch::input_frame(frame);
    // Pad commands, serviced this frame. The naming screen is the one scene
    // that reads Select, so its repeat modifier is R.
    retry_speech_sink_if_needed();
    poll_hotkeys(frame->host_keyinput, s.kind == SceneKind::Naming);
    consume_actions(c, s, m);
    watch(s, m);
    poll_state_op();
    // Audio cues age their interaction expectations, then the navigation layer
    // reports exits, floor changes and whatever the player just walked up to.
    // The field tells the cue layer whether an A press is advancing a scene
    // (a box, a script holding the player) rather than interacting with nothing.
    note_field_busy(message_box_up(s, m) || s.battle.active || s.text.printing ||
                    s.text.waiting || s.text.script_wait_button);
    cues_frame();
    puzzle_frame(s, m, frame->host_keyinput);
    nav_frame(s, m);
    emerald::dev::frame();
    return keys;
}

void install_sink(SpeakFn speak, void (*stop)(), void (*rate)(float)) {
    g_speak_fn = speak;
    g_stop_fn = stop;
    g_rate_fn = rate;
    if (g_rate_fn) g_rate_fn(g_rate);
}

void speak_now(const char* text, bool interrupt, bool allow_repeat) {
    if (text) say(text, interrupt, allow_repeat);
}

const char* controller_hotkeys_help() {
    // Three commands, no chord to remember for settings: those are changed on
    // the launcher (Android) or in the Mods menu, never by the pad.
    // Spoken from the live binds, so a remap or a command switched off is said
    // with the buttons the player actually has.
    static std::string help;
    help.clear();
    if (g_settings.read_key == kPadNone) {
        help = "The read command is off.";
        if (g_settings.repeat_key != kPadNone) {
            help += " Press ";
            help += pad_key_name(g_settings.repeat_key);
            help += " to repeat.";
        }
    } else {
        help = std::string("Press ") + pad_key_name(g_settings.read_key) +
               " to read the screen";
        if (g_settings.repeat_key != kPadNone &&
            g_settings.repeat_key == g_settings.read_key) {
            // Two commands on one button: the read is what fires, and saying so
            // is better than promising a repeat that cannot happen.
            help += ", and repeat shares it, so reading wins";
        } else if (g_settings.repeat_key != kPadNone) {
            help += ", ";
            help += pad_key_name(g_settings.repeat_key);
            help += " to repeat";
        }
        // A stop chord needs two different buttons; with both on one, holding it
        // then pressing it again is not something a pad can report.
        if (g_settings.stop_key != kPadNone && g_settings.read_key != kPadNone &&
            g_settings.stop_key != g_settings.read_key) {
            help += ", and ";
            help += pad_key_name(g_settings.stop_key);
            help += " then ";
            help += pad_key_name(g_settings.read_key);
            help += " to stop speech";
        }
        help += '.';
    }
#if defined(__ANDROID__)
    help +=
        " Tap the top-left corner of the screen to save or load a state. To "
        "change the spoken settings, quit the game and set them on the "
        "launcher screen.";
#else
    help += " The spoken settings are in the Mods menu.";
#endif
    return help.c_str();
}

void adopt_options(const SpokenOptionValues& values) {
    g_settings = settings_from(values);
    apply_settings();
}

void push_action(Action action, int arg) {
    std::lock_guard<std::mutex> lk(g_action_m);
    if (g_actions.size() >= 16) g_actions.pop_front();
    g_actions.push_back({static_cast<int>(action), arg, g_frame, g_tick});
}

void enable(bool on) {
    if (g_enabled == on) return;
    g_enabled = on;
    g_prints.clear();
    g_labels = LabelSet{};
    g_labels_prev = LabelSet{};
    g_pending_item = false;
    g_state_menu = false;
    g_state_op = StateOp{};
    g_nav.active = false;
    cues_reset();
    nav_reset();
    puzzle_reset();
    emerald::dev::reset();
    g_had_scene = false;
    g_kind = SceneKind::Unknown;
    g_menu_live = false;
    g_menu_cursor = -9999;
    g_menu_said.clear();
    g_menu_question.clear();
    g_menu_said_frame = 0;
    g_list_live = false;
    g_list_index = -9999;
    g_control = BattleControl::None;
    g_battle_cursor = -9999;
    g_surface = 0;
    g_message.clear();
    std::fprintf(stderr, "[emerald:a11y] spoken UI %s\n", on ? "enabled" : "disabled");
}

bool enabled() { return g_enabled; }

void set_speak_game_text(bool on) { g_speak_text = on; }

void set_verbosity(int level) { g_verbosity = level > 0 ? 1 : 0; }

void set_rate(float rate) {
    g_rate = std::max(0.5f, std::min(2.0f, rate));
    if (g_rate_fn) g_rate_fn(g_rate);
}

void install_slot_hotkey(SlotHotkeyFn fn) { g_slot_hotkey = fn; }

void set_launch_arguments(const std::vector<std::string>& args) {
    g_paths = launch_paths_from_args(args);
}

int state_slot() { return g_state_slot; }

void set_state_slot(int slot) { g_state_slot = clamp_state_slot(slot); }

void reset() {
    // Mod activation disables every entry hook before reset callbacks run, so
    // the text-printer probe is registered and re-enabled from here (the touch
    // policy's scene probes use the same pattern). Speech stays off until the
    // feature's activation pass runs.
    register_text_probe();
    enable(false);
    g_labels = LabelSet{};
    g_labels_prev = LabelSet{};
    g_prints.clear();
    g_nav = Nav{};
}

// ── Text printer hook ────────────────────────────────────────────────────

namespace {
int text_printer_probe(std::uint32_t address, int thumb, ArmCpuState* cpu);

void register_probe_once() {
    static bool registered = false;
    if (registered) return;
    registered = true;
    gba_mod_register_function_entry_plugin("emerald.a11y.text_printer", 0x0800467C, 1,
                                          text_printer_probe);
}
}  // namespace

void register_text_probe() {
    register_probe_once();
    gba_mod_set_function_hook_enabled("emerald.a11y.text_printer", 1);
}

namespace {

// AddTextPrinter(struct TextPrinterTemplate *template, u8 speed, callback):
// template->currentChar is the string, template->windowId at +4, y at +7.
int text_printer_probe(std::uint32_t address, int thumb, ArmCpuState* cpu) {
    (void)address;
    (void)thumb;
    if (!g_enabled || !cpu) return 0;
    const std::uint32_t template_addr = cpu->R[0] & ~1u;
    const Mem m = Mem::current();
    if (!m.ok() || !m.ptr(template_addr, 8)) return 0;
    const std::uint32_t text_addr = m.u32(template_addr);
    if (!text_addr || !m.ptr(text_addr, 1)) return 0;
    PrintEvent event;
    event.window = m.u8(template_addr + 4);
    event.y = m.u8(template_addr + 7);
    event.frame = g_frame;
    // A printed page can be long: the intro's world-building page runs to about
    // 560 characters, and cutting shorter truncated it mid-sentence ("…battle
    // others lik", then "…I've been"). The game's message buffers are 1000
    // bytes, so read the whole thing.
    event.text = decode(m, text_addr, 1000, true);
    if (event.text.empty()) return 0;
    // One label per printed line: menus and prompts print their entries as
    // lines of a single string.
    std::size_t start = 0;
    while (start <= event.text.size()) {
        std::size_t end = event.text.find('\n', start);
        if (end == std::string::npos) end = event.text.size();
        std::string line = event.text.substr(start, end - start);
        trim(&line);
        if (!line.empty()) event.lines.push_back(line);
        if (end == event.text.size()) break;
        start = end + 1;
    }
    if (event.lines.empty()) return 0;
    ++g_prints_seen;
    g_last_print_frame = g_frame;
    g_last_print = event.text;
    if (g_prints.size() >= 48) g_prints.erase(g_prints.begin());
    g_prints.push_back(std::move(event));
    return 0;   // observe only: the guest body always runs
}

}  // namespace

// ── TCP ──────────────────────────────────────────────────────────────────

namespace {

void tcp_status(std::string* out) {
    Core& c = emerald::touch::core();
    const SceneState& s = c.scene;
    const Mem m = Mem::current();
    char head[256];
    std::snprintf(head, sizeof(head),
                  "{\"ok\":true,\"prints\":%llu,\"enabled\":%s,\"frame\":%llu,\"scene\":\"%s\","
                  "\"menu\":%s,\"list\":%s,\"battle\":%s,\"speak_text\":%s,"
                  "\"verbosity\":%d,\"state_slot\":%d,\"state_menu\":%s,\"message\":",
                  static_cast<unsigned long long>(g_prints_seen),
                  g_enabled ? "true" : "false",
                  static_cast<unsigned long long>(g_frame), scene_name(s.kind),
                  s.menu.live ? "true" : "false", s.list.live ? "true" : "false",
                  s.battle.active ? "true" : "false", g_speak_text ? "true" : "false",
                  g_verbosity, g_state_slot, g_state_menu ? "true" : "false");
    *out = head;
    gbarecomp::json::append_quoted(*out, g_message);
    *out += ",\"last_print\":";
    gbarecomp::json::append_quoted(*out, g_last_print);
    *out += ",\"status\":";
    gbarecomp::json::append_quoted(*out, status_text(s, m));
    *out += ",\"items\":[";
    bool first = true;
    if (s.menu.live) {
        for (int i = s.menu.min; i <= s.menu.max && i - s.menu.min < kMaxItems; ++i) {
            std::string label = menu_label(s.menu, i);
            if (label.empty()) label = "Option " + std::to_string(i - s.menu.min + 1);  // no name captured
            if (!first) *out += ",";
            first = false;
            gbarecomp::json::append_quoted(*out, label);
        }
    } else if (s.list.live) {
        for (int i = 0; i < s.list.total && i < kMaxItems; ++i) {
            std::string label = list_item_name(m, s.list, i);
            if (!first) *out += ",";
            first = false;
            gbarecomp::json::append_quoted(*out, label);
        }
    }
    *out += "],\"selected\":";
    *out += std::to_string(surface_cursor(s));
    *out += "}";
}

// Returns false for a name that is not an action. The caller reports that: an
// unknown action used to be accepted silently, so a harness sending "north"
// instead of "up" saw ok:true and an unmoving player, which reads as a broken
// game rather than a typo.
bool tcp_action(const std::string& name, int arg) {
    // Compass aliases: navigation and the playtest harness think in compass
    // directions, the pad in up/down/left/right. Both are accepted.
    static const struct {
        const char* name;
        Action action;
    } kAliases[] = {
        {"north", Action::Up},   {"south", Action::Down},
        {"west", Action::Left},  {"east", Action::Right},
        {"a", Action::Confirm},  {"b", Action::Cancel},
    };
    for (const auto& alias : kAliases) {
        if (name == alias.name) {
            push_action(alias.action, arg);
            return true;
        }
    }
    for (int i = 1; i <= static_cast<int>(Action::SelectKey); ++i) {
        const Action action = static_cast<Action>(i);
        if (name == action_name(action)) {
            push_action(action, arg);
            return true;
        }
    }
    return false;
}

}  // namespace

int tcp_command(const char* request, void (*write)(void*, const char*, std::size_t),
                void* ctx) {
    if (emerald::touch::tcp_command(request, write, ctx)) return 1;
    if (!request || !std::strstr(request, "\"emerald_a11y")) return 0;
    gbarecomp::json::Value req;
    if (!gbarecomp::json::parse(request, req) || !req.is_object()) return 0;
    const std::string cmd = req.str("cmd");
    std::string out;
    auto emit = [&] { write(ctx, out.data(), out.size()); };

    if (cmd == "emerald_a11y_status") {
        tcp_status(&out);
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_log") {
        out = "{\"ok\":true,\"utterances\":[";
        bool first = true;
        std::lock_guard<std::mutex> lk(g_log_m);
        for (const LogEntry& e : g_log) {
            if (!first) out += ",";
            first = false;
            out += "{\"frame\":" + std::to_string(e.frame) + ",\"seq\":" +
                   std::to_string(e.seq) + ",\"interrupt\":" +
                   std::to_string(e.interrupt) + ",\"text\":";
            gbarecomp::json::append_quoted(out, e.text);
            out += "}";
        }
        out += "]}";
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_action") {
        const std::string name = req.str("action");
        if (!tcp_action(name, static_cast<int>(req.integer("index", 0)))) {
            out = gbarecomp::json::error_reply("unknown action: " + name);
            emit();
            return 1;
        }
        out = "{\"ok\":true}";
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_speak") {
        speak_now(req.str("text").c_str(), true);
        out = "{\"ok\":true}";
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_nav") {
        NavState n;
        read_nav(Mem::current(), &n);
        out = nav_json(n);
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_target") {
        // Navigation target: "tell me when I get there". Without arguments it
        // clears the target; with x/y (and the current map by default) it arms
        // one, which the bot uses to step a route and confirm each waypoint.
        if (req.integer("clear", 0) != 0) {
            nav_clear_target();
            out = "{\"ok\":true,\"clear\":true}";
            emit();
            return 1;
        }
        NavState here;
        read_nav(Mem::current(), &here);
        const int x = static_cast<int>(req.integer("x", here.x));
        const int y = static_cast<int>(req.integer("y", here.y));
        const int group = static_cast<int>(req.integer("map_group", here.mapGroup));
        const int num = static_cast<int>(req.integer("map_num", here.mapNum));
        nav_set_target(group, num, x, y);
        out = "{\"ok\":true,\"target\":[" + std::to_string(x) + "," +
              std::to_string(y) + "]}";
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_cues") {
        out = "{\"ok\":true,\"spoken\":";
        out += spoken_alongside() ? "true" : "false";
        out += ",\"table\":[";
        for (int i = 0; i < cue_table_size(); ++i) {
            if (i) out += ',';
            gbarecomp::json::append_quoted(out, cue_table_row(i));
        }
        out += "]}";
        emit();
        return 1;
    }
    if (cmd == "emerald_a11y_cue") {
        // Test/tuning hook: play one named cue, optionally toggling the spoken
        // announcements that ride alongside the sounds.
        const int spoken = static_cast<int>(req.integer("spoken", -1));
        if (spoken >= 0) set_spoken_alongside(spoken != 0);
        const std::string name = req.str("name");
        bool played = false;
        for (int i = 0; i < cue_table_size(); ++i) {
            const Cue cue = static_cast<Cue>(i);
            if (name != cue_name(cue)) continue;
            play_cue(cue, req.str("say").c_str());
            played = true;
            break;
        }
        out = played ? "{\"ok\":true}" : gbarecomp::json::error_reply("unknown cue");
        emit();
        return 1;
    }
    out = gbarecomp::json::error_reply("unknown emerald_a11y command");
    emit();
    return 1;
}

}  // namespace emerald::accessibility
