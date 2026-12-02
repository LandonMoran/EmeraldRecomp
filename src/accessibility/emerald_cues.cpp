// emerald_cues.cpp — audio-cue table and rate limiting. See emerald_cues.h.
//
// Asset provenance (sources, authors, licenses, hashes) is documented in
// docs/a11y-sfx.md; the packaged files live in
// android/app/src/main/assets/a11y/sfx/. A cue whose asset is missing still
// works: the Android player synthesizes a short fallback tone, and desktop
// builds log the cue.

#include "emerald_cues.h"

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include "emerald_a11y.h"   // Action, speak_now

namespace emerald::accessibility {
namespace {

// ── The mapping: event → asset + rate limits ─────────────────────────────
// Extend by adding a row (and an enumerator). `asset` is a base name; the
// packaged file is <asset>.ogg. Cooldowns are in frames at 60 Hz.
struct CueSpec {
    const char* name;
    const char* asset;
    int cooldown;
    int priority;
    const char* description;
};

constexpr CueSpec kCueTable[] = {
    // name              asset            cool  pri  description
    {"door",             "door",          180,  3,  "a door or exit warp is adjacent"},
    {"stairs_up",        "stairs_up",     120,  3,  "stairs leading up are adjacent"},
    {"stairs_down",      "stairs_down",   120,  3,  "stairs leading down are adjacent"},
    {"map_transition",   "map",            90,  4,  "the map changed (new area)"},
    {"npc",              "npc",           240,  2,  "a person is adjacent"},
    {"object",           "object",        240,  2,  "an interactive object is adjacent"},
    {"item",             "item",          180,  3,  "a collectible is adjacent"},
    {"target",           "target",        120,  2,  "a navigation target was reached"},
    {"interact_ok",      "ok",             40,  1,  "an interaction produced game text"},
    {"interact_fail",    "fail",          120,  2,  "an interaction produced nothing"},
    {"sign",             "sign",          240,  2,  "a sign, clock or TV: something to read"},
    {"trainer",          "trainer",       240,  3,  "a trainer, not just a person"},
    // Footsteps. The cooldown is short on purpose: a step cue that is rate
    // limited like the others would go silent exactly when the player is walking
    // quickly, which is when knowing they are moving matters most. Priority 0
    // keeps them from blocking a door or a sign, and they ignore the global gap
    // so a landmark beacon cannot swallow the step being counted.
    {"step",             "step",           6,  0,  "a step on ordinary ground"},
    {"step_grass",       "step_grass",     6,  0,  "a step in grass"},
    {"step_sand",        "step_sand",      6,  0,  "a step on soft sand"},
    {"step_water",       "step_water",     6,  0,  "a step while surfing"},
    {"step_ice",         "step_ice",       6,  0,  "a step on ice"},
    {"step_ash",         "step_ash",       6,  0,  "a step in deep ash"},
    {"wall",             "wall",          30,  2,  "a step the game refused"},
    {"ladder",           "ladder",       180,  3,  "a ladder is nearby"},
    {"berry_tree",       "berry_tree",   240,  2,  "a berry tree is nearby"},
    {"step_stairs",      "stairs_ping",    6,  0,  "a step on stairs, and the stair presence ping"},
    // Terrain cues. Ice and holes re-trigger when you walk back over the same
    // tile, so their cooldowns are long enough to be information rather than a
    // rattle; the waterfall repeats while you stand at it, which is the point
    // (it says "you are still at the edge").
    {"ice_crack",        "ice_crack",     24,  2,  "stepped onto cracked ice"},
    {"thin_ice",         "thin_ice",     120,  2,  "thin ice underfoot"},
    {"waterfall",        "waterfall",    180,  1,  "a waterfall underfoot or in front"},
    {"fall",             "fall",          90,  3,  "a hole or pit underfoot"},
    // A click per menu step, short enough to survive fast paging; a boulder cue
    // for the thing that does not move unless pushed; a switch cue for the tile
    // that answered the press.
    {"menu_click",       "menu_click",     6,  1,  "the menu cursor moved"},
    {"boulder",          "boulder",       60,  2,  "a pushable boulder is in the way"},
    {"switch",           "switch",        30,  2,  "a floor plate or switch was pressed"},
};

static_assert(static_cast<int>(Cue::Count) ==
                  static_cast<int>(sizeof(kCueTable) / sizeof(kCueTable[0])),
              "kCueTable must have one row per Cue enumerator");

constexpr int kGlobalGapFrames = 12;      // no two cues closer than this
// 45 frames was shorter than a script takes to print: a trainer's "I saw you!"
// scene arms on the press, the script runs, and the first line lands later, so
// the press was reported as an interaction that produced nothing and the fail
// cue sounded over a conversation that had just started. 90 frames still gives
// an empty press its answer about a second and a half later.
constexpr int kInteractDeadline = 90;     // frames to wait for text after A
constexpr int kMaxSaid = 160;

CueFn g_sink = nullptr;
bool g_spoken = true;

bool g_has_cued = false;
int g_last_cue_frame = -100000;
// Every slot starts far in the past, so the first cue of a session is never
// suppressed by its own cooldown (a zero-filled array would mute each cue until
// its cooldown had elapsed).
struct LastFrameOf {
    int v[static_cast<int>(Cue::Count)];
    LastFrameOf() {
        for (int i = 0; i < static_cast<int>(Cue::Count); ++i) v[i] = -100000;
    }
    int& operator[](int i) { return v[i]; }
    const int& operator[](int i) const { return v[i]; }
};
LastFrameOf g_last_frame_of;
// When a beacon of this cue last sounded. Separate from the announcement
// cooldown: standing next to a door keeps the sound going without re-speaking.
LastFrameOf g_beacon_frame;
// A landmark's presence pulse. 30 frames (0.5 s) is longer than every beacon
// sample except npc.ogg (0.49 s), so a pulse never overlaps its own tail, and
// slow enough to read as a reminder rather than a rhythm. A stair step forces a
// ping and restarts the interval.
constexpr int kBeaconFrames = 30;
// Only one landmark pulses at a time. Each cue used to run its own 30-frame
// clock, so standing in a doorway beside a person and a sign was three loops
// starting on three different frames - the room simply would not stop making
// noise, which is what "everything pulses" sounds like. One pulse per window is
// a presence you can follow; the cues take turns (see cues_frame).
constexpr int kBeaconGlobalGapFrames = 30;
// A pulse the window refused waits its turn, but not forever: a landmark the
// player walked away from must not sound a second later.
constexpr int kBeaconWantFrames = 60;
int g_last_beacon_frame = -100000;
// Frame each beacon was first refused a slot, or -100000 when it wants nothing.
LastFrameOf g_beacon_want;
int g_priority_of_last = -1;

bool g_expect_open = false;
bool g_field_busy = false;
int g_expect_deadline = 0;
// A result cue the rate limiter refused is not news that never happened. The
// interaction succeeded (or failed); only its earcon lost the slot to a cue that
// sounded a frame or two earlier. Dropping it for good is why a press made right
// after a door or a map line could be silent even though the layer had decided
// to sound it. Held for one global-gap window, then given up (a success tone
// arriving half a second late is worse than none, and the text is still spoken).
bool g_ok_pending = false;
int g_ok_frame = 0;
bool g_fail_pending = false;
int g_fail_frame = 0;
constexpr int kResultCueRetryFrames = kGlobalGapFrames + 2;
int g_frame = 0;

const CueSpec& spec_of(Cue cue) {
    const int i = static_cast<int>(cue);
    if (i < 0 || i >= static_cast<int>(Cue::Count)) return kCueTable[0];
    return kCueTable[i];
}

}  // namespace

const char* cue_name(Cue cue) { return spec_of(cue).name; }
const char* cue_asset(Cue cue) { return spec_of(cue).asset; }
int cue_cooldown_frames(Cue cue) { return spec_of(cue).cooldown; }
int cue_priority(Cue cue) { return spec_of(cue).priority; }

int cue_table_size() { return static_cast<int>(sizeof(kCueTable) / sizeof(kCueTable[0])); }

const char* cue_table_row(int index) {
    if (index < 0 || index >= cue_table_size()) return nullptr;
    static std::string row;
    const CueSpec& s = kCueTable[index];
    row = std::string(s.name) + "|" + s.asset + "|" + std::to_string(s.cooldown) +
          "|" + std::to_string(s.priority) + "|" + s.description;
    return row.c_str();
}

void install_cue_sink(CueFn fn) { g_sink = fn; }

bool cue_sink_installed() { return g_sink != nullptr; }

bool spoken_alongside() { return g_spoken; }
void set_spoken_alongside(bool on) { g_spoken = on; }

bool play_cue(Cue cue, const char* say, int pan) {
    const int i = static_cast<int>(cue);
    if (i < 0 || i >= static_cast<int>(Cue::Count)) return false;
    const CueSpec& spec = kCueTable[i];

    // Per-cue cooldown: the same announcement must not retrigger while the
    // player is still standing on it. The presence sound is a beacon, not this.
    if (g_frame - g_last_frame_of.v[i] < spec.cooldown) return false;

    // Global gap: unless this cue outranks whatever just sounded, drop it
    // rather than queue (a queued cue would be stale by the time it plays).
    // Footsteps (priority 0) are exempt: a door line or a map cue must not
    // erase the step the player is counting. They still cannot block a higher
    // cue, because that cue outranks the gap a step just set.
    const bool footsteps = spec.priority == 0;
    if (!footsteps && g_has_cued && g_frame - g_last_cue_frame < kGlobalGapFrames &&
        spec.priority <= g_priority_of_last) {
        return false;
    }

    g_last_frame_of.v[i] = g_frame;
    g_beacon_frame[i] = g_frame;   // the announcement is the first pulse
    g_beacon_want[i] = -100000;    // and it answered any pending pulse
    // A stair sentence and the stair presence ping are different cues for the
    // same landmark, so without this the ping fired on top of the sentence
    // announcing it: two sounds at once the moment you turned to face stairs.
    if (cue == Cue::StairsUp || cue == Cue::StairsDown) {
        const int ping = static_cast<int>(Cue::StepStairs);
        g_beacon_frame[ping] = g_frame;
        g_beacon_want[ping] = -100000;
    }
    g_last_cue_frame = g_frame;
    g_has_cued = true;
    g_priority_of_last = spec.priority;

    const char* spoken = nullptr;
    if (g_spoken && say && say[0]) spoken = say;

    // Clamp here, not at the sink: every platform would otherwise repeat the
    // bounds check, and a runaway value must not become a silent cue.
    if (pan < -1000) pan = -1000;
    if (pan > 1000) pan = 1000;

    if (g_sink) {
        g_sink(spec.asset, spoken, 0, pan);
    } else {
        std::fprintf(stderr, "[emerald:a11y] cue: %s (%s)%s%s%s%d\n", spec.name, spec.asset,
                     spoken ? " + speak: " : "", spoken ? spoken : "",
                     pan != 0 ? " pan=" : "", pan != 0 ? pan : 0);
    }
    if (spoken) speak_now(spoken, false);
    return true;
}

bool play_cue_beacon(Cue cue, bool force) {
    const int i = static_cast<int>(cue);
    if (i < 0 || i >= static_cast<int>(Cue::Count)) return false;
    if (!force && g_frame - g_beacon_frame[i] < kBeaconFrames) return false;
    // The shared window: this landmark has to wait until the last pulse is half
    // a second old. It stays wanted, and cues_frame gives the slot to whichever
    // landmark has been waiting longest, so a door that re-arms every frame
    // cannot starve the person standing beside it.
    if (!force && g_frame - g_last_beacon_frame < kBeaconGlobalGapFrames) {
        if (g_beacon_want[i] < 0) g_beacon_want[i] = g_frame;
        return false;
    }
    g_beacon_frame[i] = g_frame;
    g_last_beacon_frame = g_frame;
    g_beacon_want[i] = -100000;
    const CueSpec& spec = kCueTable[i];
    // Sound only. No speech, and no touch of the global gap: a landmark that
    // keeps sounding must not silence a step, a sign line, or a map name.
    if (g_sink) {
        g_sink(spec.asset, nullptr, 0, 0);
    } else {
        std::fprintf(stderr, "[emerald:a11y] cue: %s (%s) beacon\n", spec.name, spec.asset);
    }
    return true;
}

void note_field_busy(bool busy) {
    g_field_busy = busy;
}

void note_action(int action) {
    // Only A is an interaction. B (cancel) frequently does nothing on purpose,
    // and reporting that as a failed interaction would just add noise.
    const Action a = static_cast<Action>(action);
    if (a != Action::Confirm) return;
    // While a box, script or battle owns the field, A advances it: the press is
    // a page turn, not an interaction waiting on something to happen.
    if (g_field_busy) return;
    g_expect_open = true;
    g_expect_deadline = g_frame + kInteractDeadline;
}

void note_game_text() {
    if (!g_expect_open) return;
    g_expect_open = false;
    // The cue may be refused by the global gap because something else sounded
    // this instant; cues_frame retries it for one gap window instead of losing
    // it. Returning the result here is not enough: no caller acts on it.
    if (!play_cue(Cue::InteractOk, nullptr)) {
        g_ok_pending = true;
        g_ok_frame = g_frame;
    }
}

void cues_frame() {
    ++g_frame;
    // A script that has started but not yet printed keeps the expectation alive:
    // the field being locked is the game working on the press.
    if (g_expect_open && g_field_busy) g_expect_deadline = g_frame + kInteractDeadline;
    if (g_expect_open && g_frame > g_expect_deadline) {
        g_expect_open = false;
        if (!play_cue(Cue::InteractFail, nullptr)) {
            g_fail_pending = true;
            g_fail_frame = g_frame;
        }
    }
    if (g_ok_pending) {
        if (play_cue(Cue::InteractOk, nullptr) ||
            g_frame - g_ok_frame >= kResultCueRetryFrames)
            g_ok_pending = false;
    }
    if (g_fail_pending) {
        if (play_cue(Cue::InteractFail, nullptr) ||
            g_frame - g_fail_frame >= kResultCueRetryFrames)
            g_fail_pending = false;
    }
    // The shared beacon window opens: give it to the landmark that has been
    // waiting longest, and give up on one whose landmark is long gone.
    if (g_frame - g_last_beacon_frame >= kBeaconGlobalGapFrames) {
        int pick = -1;
        for (int i = 0; i < static_cast<int>(Cue::Count); ++i) {
            if (g_beacon_want[i] < 0) continue;
            if (g_frame - g_beacon_want[i] > kBeaconWantFrames) {
                g_beacon_want[i] = -100000;
                continue;
            }
            if (pick < 0 || g_beacon_want[i] < g_beacon_want[pick]) pick = i;
        }
        if (pick >= 0) {
            g_beacon_want[pick] = -100000;
            g_beacon_frame[pick] = g_frame;
            g_last_beacon_frame = g_frame;
            if (g_sink) {
                g_sink(kCueTable[pick].asset, nullptr, 0, 0);
            } else {
                std::fprintf(stderr, "[emerald:a11y] cue: %s (%s) beacon\n",
                             kCueTable[pick].name, kCueTable[pick].asset);
            }
        }
    }
}

void cues_reset() {
    g_has_cued = false;
    g_last_cue_frame = -100000;
    g_priority_of_last = -1;
    g_last_beacon_frame = -100000;
    for (int i = 0; i < static_cast<int>(Cue::Count); ++i) {
        g_last_frame_of[i] = -100000;
        g_beacon_frame[i] = -100000;
        g_beacon_want[i] = -100000;
    }
    g_expect_open = false;
    g_expect_deadline = 0;
    g_ok_pending = false;
    g_ok_frame = 0;
    g_fail_pending = false;
    g_fail_frame = 0;
    g_frame = 0;
}

}  // namespace emerald::accessibility
