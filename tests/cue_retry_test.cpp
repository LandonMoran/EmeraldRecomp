// cue_retry_test.cpp — an interaction's earcon must survive the rate limiter.
//
// The layering rule in emerald_cues.h is "a cue dropped by a cooldown must not
// be remembered as announced". Navigation honours that (it only records a cue
// as announced when play_cue returned true) but the interaction result cues did
// not: note_game_text() and the failed-interaction deadline in cues_frame()
// called play_cue() once and threw the false away. A press made within twelve
// frames of a door, a map change or a sign therefore had no success sound and
// no failure sound either — the cue existed in the table and reached the sink
// in isolation, but the real sequence dropped it forever.
//
// These checks drive the real emerald_cues.cpp (no copies) with a recording
// sink. Against the previous code, checks 1 and 2 never see their cue at all;
// against the fix, both arrive once the global gap clears and never repeat.
//
// Build: g++ -std=c++20 -Isrc tests/cue_retry_test.cpp \
//            src/accessibility/emerald_cues.cpp

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "accessibility/emerald_a11y.h"
#include "accessibility/emerald_cues.h"

namespace a11y = emerald::accessibility;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

// ── The sink ─────────────────────────────────────────────────────────────

static std::vector<std::string> g_assets;
static std::vector<int> g_pans;
static std::vector<std::string> g_says;

namespace emerald::accessibility {
void speak_now(const char*, bool, bool) {}
}  // namespace emerald::accessibility

static int count_asset(const char* asset) {
    int n = 0;
    for (const std::string& a : g_assets)
        if (a == asset) ++n;
    return n;
}

static void reset_all() {
    a11y::cues_reset();
    a11y::install_cue_sink([](const char* asset, const char* say, int, int pan) {
        if (asset) {
            g_assets.emplace_back(asset);
            g_pans.push_back(pan);
            g_says.emplace_back(say ? say : "");
        }
    });
    g_assets.clear();
    g_pans.clear();
    g_says.clear();
}

// A side on a cue has to survive the layer, because the platform can only pan
// what it is given: Pokemon Access pans its movement sounds by direction, and
// this is the seam that carries the direction to SoundPool.
static void check_pan_reaches_platform() {
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::Wall, nullptr, -650));
    CHECK(!g_pans.empty() && g_pans.back() == -650);
    // Out-of-range values are clamped, not passed through as a silent stream.
    a11y::cues_reset();
    CHECK(a11y::play_cue(a11y::Cue::Wall, nullptr, 5000));
    CHECK(!g_pans.empty() && g_pans.back() == 1000);
    a11y::cues_reset();
    CHECK(a11y::play_cue(a11y::Cue::Wall, nullptr, -5000));
    CHECK(!g_pans.empty() && g_pans.back() == -1000);
    // An un-panned cue is centred, exactly as before this change.
    a11y::cues_reset();
    CHECK(a11y::play_cue(a11y::Cue::Wall));
    CHECK(!g_pans.empty() && g_pans.back() == 0);
}

// The interaction result must arrive even when another cue took the gap first.
// Old code: play_cue(InteractOk) returns false inside note_game_text(), nobody
// retries, "ok" never appears in the sink for the whole session.
static void check_success_survives_gap() {
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::MapTransition));   // frame 0, "map"
    CHECK(count_asset("map") == 1);
    // The player presses A while the map line is still fresh.
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    a11y::note_game_text();
    // The cue is refused now — that part is intended rate limiting.
    CHECK(count_asset("ok") == 0);
    int first_ok = -1;
    for (int f = 1; f <= 60; ++f) {
        a11y::cues_frame();
        if (first_ok < 0 && count_asset("ok") > 0) first_ok = f;
    }
    CHECK(first_ok > 0);
    CHECK(first_ok <= 14);   // one global-gap window, not "eventually"
    CHECK(count_asset("ok") == 1);
    CHECK(count_asset("fail") == 0);   // text arrived: never a failure cue
}

// Same for the deadline: a failure cue that lands on a busy moment still sounds.
// Old code: play_cue(InteractFail) at the deadline returns false inside
// cues_frame(), the expectation is already cleared, and the cue is gone.
static void check_failure_survives_gap() {
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::Door));   // frame 0, priority 3
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));   // deadline 90
    int fail_frame = -1;
    for (int f = 1; f <= 130; ++f) {
        // A stair cue two frames before the deadline occupies the gap.
        if (f == 88) CHECK(a11y::play_cue(a11y::Cue::StairsUp));
        a11y::cues_frame();
        if (fail_frame < 0 && count_asset("fail") > 0) fail_frame = f;
    }
    CHECK(count_asset("fail") == 1);
    CHECK(fail_frame >= 91);   // not before the deadline
    CHECK(fail_frame <= 105);  // ...and not much after it
    CHECK(count_asset("ok") == 0);
}

// The field being busy (a box, a script, a battle) means an A press is paging
// that scene, not an interaction with nothing: no failure cue, however long it
// takes the game to print. Old code fired InteractFail on a trainer's opening
// line and on the Pokédex grant.
static void check_busy_field_never_fails() {
    reset_all();
    a11y::note_field_busy(true);
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    for (int f = 0; f < 200; ++f) a11y::cues_frame();
    CHECK(count_asset("fail") == 0);
    // The press never armed an expectation, so the success cue stays silent too:
    // the scene's own text is what the player hears.
    a11y::note_game_text();
    CHECK(count_asset("ok") == 0);
    a11y::note_field_busy(false);
    // With the field free again an empty press reports itself as before.
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    for (int f = 0; f < 130; ++f) a11y::cues_frame();
    CHECK(count_asset("fail") == 1);
}

// A retried cue is delivered once, not once per frame while the gap is open.
static void check_no_repeat() {
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::Sign));
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    a11y::note_game_text();
    for (int f = 0; f < 120; ++f) a11y::cues_frame();
    CHECK(count_asset("ok") == 1);
}

// A press that produces text long after the gap is unaffected: the cue sounds
// immediately, as before.
static void check_uncontended_path_unchanged() {
    reset_all();
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    a11y::note_game_text();
    CHECK(count_asset("ok") == 1);
    for (int f = 0; f < 30; ++f) a11y::cues_frame();
    CHECK(count_asset("ok") == 1);
    CHECK(count_asset("fail") == 0);
}

// Two presses in the same window: the second success cue waits for its own
// cooldown rather than stacking, and does not turn into a failure sound.
static void check_second_press_after_first() {
    reset_all();
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    a11y::note_game_text();   // "ok" at frame 0
    CHECK(count_asset("ok") == 1);
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));   // deadline 90
    for (int f = 0; f < 10; ++f) a11y::cues_frame();
    a11y::note_game_text();   // inside the 40-frame cooldown: dropped
    for (int f = 0; f < 60; ++f) a11y::cues_frame();
    CHECK(count_asset("ok") == 1);   // still exactly one
    CHECK(count_asset("fail") == 0);
}

// The terrain cues exist as real rows with their own assets and limits: these
// are the four events a footstep cannot carry (the ground giving way).
static void check_terrain_cue_rows() {
    reset_all();
    CHECK(std::strcmp(a11y::cue_asset(a11y::Cue::IceCrack), "ice_crack") == 0);
    CHECK(std::strcmp(a11y::cue_asset(a11y::Cue::ThinIce), "thin_ice") == 0);
    CHECK(std::strcmp(a11y::cue_asset(a11y::Cue::Waterfall), "waterfall") == 0);
    CHECK(std::strcmp(a11y::cue_asset(a11y::Cue::Fall), "fall") == 0);
    // The waterfall has to be able to repeat while you stand at it, and a hole
    // has to outrank a footstep in the same frame.
    CHECK(a11y::cue_cooldown_frames(a11y::Cue::Waterfall) >= 120);
    CHECK(a11y::cue_priority(a11y::Cue::Fall) > a11y::cue_priority(a11y::Cue::Step));
    CHECK(a11y::cue_table_size() == static_cast<int>(a11y::Cue::Count));
}

// Doors are the cue a player meets several of in a few seconds. The cooldown is
// per cue class, not per door, so a 180-frame cooldown silenced every door after
// the first in a row of houses or a Centre next to a Mart. The warp the nav layer
// remembers already stops a repeat of the same door, so the cooldown only has to
// separate two calls in the same instant.
static void check_two_doors_in_a_row() {
    reset_all();
    CHECK(a11y::cue_cooldown_frames(a11y::Cue::Door) <= 60);
    CHECK(a11y::cue_priority(a11y::Cue::Door) >
          a11y::cue_priority(a11y::Cue::MapTransition));
    CHECK(a11y::play_cue(a11y::Cue::Door, nullptr));
    for (int f = 0; f < 31; ++f) a11y::cues_frame();
    CHECK(a11y::play_cue(a11y::Cue::Door, nullptr));
    CHECK(count_asset("door") == 2);
    // Walking into a room and immediately facing its exit: the map cue used to
    // outrank the door and the door lost the gap.
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::MapTransition, nullptr));
    a11y::cues_frame();
    CHECK(a11y::play_cue(a11y::Cue::Door, nullptr));
    CHECK(count_asset("door") == 1);
}

// Sound and speech together: every cue the player meets says what happened as
// well as sounding, except the three cases where a sentence would be worse than
// the sound (a step per tile, the menu click whose row already speaks, and the
// A-press results the game's own text covers).
static void check_every_cue_speaks_or_is_deliberately_silent() {
    int with_line = 0;
    int silent = 0;
    for (int i = 0; i < static_cast<int>(a11y::Cue::Count); ++i) {
        const a11y::Cue cue = static_cast<a11y::Cue>(i);
        reset_all();
        CHECK(a11y::play_cue(cue, nullptr));
        const char* fallback = a11y::cue_default_say(cue);
        CHECK(g_says.size() == 1);
        if (fallback && fallback[0]) {
            CHECK(g_says.size() == 1 && g_says[0] == fallback);
            ++with_line;
        } else {
            CHECK(g_says.size() == 1 && g_says[0].empty());
            ++silent;
        }
    }
    CHECK(with_line >= 15);
    CHECK(silent == 8);      // 6 steps, the menu click, and the two A results
    // The same cue table the sounds come from: nothing may be a sound with no
    // way to say it, and the deliberate silences stay deliberate.
    CHECK(a11y::cue_default_say(a11y::Cue::Door) != nullptr);
    CHECK(a11y::cue_default_say(a11y::Cue::ThinIce) != nullptr);
    CHECK(a11y::cue_default_say(a11y::Cue::Step) == nullptr);
    CHECK(a11y::cue_default_say(a11y::Cue::MenuClick) == nullptr);
    // A caller with a richer line keeps it; the default only fills a gap.
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::Door, "Door two steps north.", 0));
    CHECK(g_says.size() == 1 && g_says[0] == "Door two steps north.");
    // And a caller that spoke the line itself passes "" so the sound lands
    // without the same fact being said twice (the pit line must stay
    // repeatable, which the default path is not).
    reset_all();
    CHECK(a11y::play_cue(a11y::Cue::Fall, "", 0));
    CHECK(count_asset("fall") == 1);
    CHECK(g_says.size() == 1 && g_says[0].empty());
}

int main() {
    check_every_cue_speaks_or_is_deliberately_silent();
    check_two_doors_in_a_row();
    check_terrain_cue_rows();
    check_pan_reaches_platform();
    check_success_survives_gap();
    check_failure_survives_gap();
    check_busy_field_never_fails();
    check_no_repeat();
    check_uncontended_path_unchanged();
    check_second_press_after_first();
    if (g_failures == 0) {
        std::printf("cue_retry_test: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("cue_retry_test: %d of %d checks FAILED\n", g_failures, g_checks);
    return 1;
}
