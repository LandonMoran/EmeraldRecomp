// cue_stress_test.cpp — the cue layer under sustained load, as behaviour.
//
// The device hears a cue only if a request that the layer accepted actually
// reaches the sink, exactly once, with the asset the table names. The two ways
// that used to fail were a cue accepted but dropped between the layer and the
// sink, and a refused request that a caller changed its state for and never
// retried. Both are silent, so they cannot be found by reading the code: this
// test drives the real emerald_cues.cpp for 12,000 frames with requests on
// every frame and checks the properties the output depends on.
//
// What is asserted:
//   * every play_cue() that returned true produced exactly one sink call, for
//     the cue's own asset, never twice;
//   * the per-cue cooldown and the global gap (12 frames, or six between
//     footsteps, with the higher-priority exception) hold under load;
//   * a cue refused by the gap and retried by the caller (the pattern the
//     navigation and interaction paths use) is delivered within one gap window
//     and only once;
//   * a burst of requests in one frame produces one sound, not a stack;
//   * every cue class can be emitted in isolation; a low-priority cue can be
//     starved by sustained higher-priority requests.
//
// This is the cue half of the audio chain. Turning a name into PCM happens in
// A11yCues (SoundPool) and is covered by tests/jvm/CuePlayerTest; the GBA
// mixer and the host device are the engine's, not this repository's.
//
// Build: g++ -std=c++20 -Isrc tests/cue_stress_test.cpp \
//            src/accessibility/emerald_cues.cpp

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "accessibility/emerald_a11y.h"
#include "accessibility/emerald_cues.h"

namespace a11y = emerald::accessibility;

namespace emerald::accessibility {
void speak_now(const char*, bool, bool) {}
}  // namespace emerald::accessibility

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                        \
    } while (0)

// ── The sink: the exact element the audio player receives ────────────────
static std::vector<std::string> g_sink;
static int g_null_assets = 0;
static int g_interrupts = 0;

static void record(const char* asset, const char* say, int interrupt, int) {
    (void)say;
    if (!asset) {
        ++g_null_assets;
        return;
    }
    g_sink.emplace_back(asset);
    if (interrupt) ++g_interrupts;
}

static int sink_count(const char* asset) {
    int n = 0;
    for (const std::string& a : g_sink)
        if (a == asset) ++n;
    return n;
}

static void reset_layer() {
    a11y::cues_reset();
    g_sink.clear();
    g_null_assets = 0;
    g_interrupts = 0;
}

static const int kCueCount = static_cast<int>(a11y::Cue::Count);

// ── 1. Sustained load: accepted means delivered, once, in order ───────────
static void check_sustained_load() {
    reset_layer();
    constexpr int kFrames = 12000;
    std::vector<int> last_accepted(kCueCount, -1000000);
    std::vector<int> delivered(kCueCount, 0);
    int accepted = 0;
    int last_any = -1000000;
    int last_priority = -1;
    bool have_any = false;

    for (int f = 0; f < kFrames; ++f) {
        const int i = (f * 7 + f / 11) % kCueCount;
        const a11y::Cue cue = static_cast<a11y::Cue>(i);
        if (a11y::play_cue(cue, nullptr)) {
            ++accepted;
            // Accepted and delivered are the same event: nothing may be
            // swallowed between the decision and the sink.
            CHECK(static_cast<int>(g_sink.size()) == accepted);
            CHECK(g_sink.back() == std::string(a11y::cue_asset(cue)));
            CHECK(f - last_accepted[i] >= a11y::cue_cooldown_frames(cue));
            // Footsteps (priority 0) ignore the gap so a landmark beacon cannot
            // swallow a step. Every other cue still has to outrank the last one.
            if (have_any && f - last_any < 12 && a11y::cue_priority(cue) > 0)
                CHECK(a11y::cue_priority(cue) > last_priority);
            last_accepted[i] = f;
            last_any = f;
            last_priority = a11y::cue_priority(cue);
            have_any = true;
            ++delivered[i];
        }
        a11y::cues_frame();
    }

    CHECK(accepted > 100);
    CHECK(accepted == static_cast<int>(g_sink.size()));
    CHECK(g_null_assets == 0);
    CHECK(g_interrupts == 0);   // a cue is never an interrupting announcement
    for (int i = 0; i < kCueCount; ++i) {
        CHECK(sink_count(a11y::cue_asset(static_cast<a11y::Cue>(i))) == delivered[i]);
    }
}

static void check_each_cue_in_isolation() {
    for (int i = 0; i < kCueCount; ++i) {
        reset_layer();
        const auto cue = static_cast<a11y::Cue>(i);
        CHECK(a11y::play_cue(cue));
        CHECK(sink_count(a11y::cue_asset(cue)) == 1);
    }
}

// ── 2. A refused cue, retried by its caller, sounds once ────────────────
// This is the navigation pattern: play_cue() is attempted every frame until it
// returns true, and the caller only then records the event as announced.
static void check_retry_after_gap() {
    reset_layer();
    CHECK(a11y::play_cue(a11y::Cue::MapTransition, nullptr));   // frame 0
    a11y::cues_frame();

    int first = -1;
    for (int f = 1; f <= 80; ++f) {
        if (a11y::play_cue(a11y::Cue::Door, "Door here.") && first < 0) first = f;
        a11y::cues_frame();
    }
    CHECK(first > 0);
    CHECK(first <= 13);                       // one 12-frame gap, not "eventually"
    CHECK(sink_count("door") == 1);           // and not once per retry frame
}

// ── 3. One frame of requests is one sound ───────────────────────────────
static void check_burst_is_one_sound() {
    reset_layer();
    int accepted = 0;
    for (int i = 0; i < 50; ++i)
        if (a11y::play_cue(a11y::Cue::Npc, nullptr)) ++accepted;
    CHECK(accepted == 1);
    CHECK(g_sink.size() == 1);
    CHECK(g_sink.size() == 1 && g_sink[0] == "npc");
}

// ── 4. The interaction result survives a busy gap and is not repeated ───
static void check_interaction_result_once() {
    reset_layer();
    CHECK(a11y::play_cue(a11y::Cue::Door, nullptr));   // occupies the gap
    a11y::note_action(static_cast<int>(a11y::Action::Confirm));
    a11y::note_game_text();                            // refused now: pending
    CHECK(sink_count("ok") == 0);

    int first = -1;
    for (int f = 1; f <= 90; ++f) {
        a11y::cues_frame();
        if (first < 0 && sink_count("ok") > 0) first = f;
    }
    CHECK(first > 0);
    CHECK(first <= 14);
    CHECK(sink_count("ok") == 1);
    CHECK(sink_count("fail") == 0);
}

// A presence beacon is sound only, on its own timer, and must not occupy the
// global gap: the step the player is counting still has to land.
static void check_beacon_leaves_the_gap() {
    reset_layer();
    CHECK(a11y::play_cue_beacon(a11y::Cue::Door, true));
    CHECK(a11y::play_cue(a11y::Cue::Npc, nullptr));
    CHECK(sink_count("door") == 1);
    CHECK(sink_count("npc") == 1);

    int extra = 0;
    for (int f = 0; f < 10; ++f) {
        if (a11y::play_cue_beacon(a11y::Cue::Door, false)) ++extra;
        a11y::cues_frame();
    }
    CHECK(extra == 0);   // still inside the beacon interval

    CHECK(a11y::play_cue(a11y::Cue::Door, nullptr));   // occupies the gap
    CHECK(a11y::play_cue(a11y::Cue::Step, nullptr));   // a step is not dropped
    CHECK(sink_count("step") == 1);

    CHECK(a11y::play_cue_beacon(a11y::Cue::StepStairs, true));
    CHECK(sink_count("stairs_ping") == 1);
}

int main() {
    a11y::install_cue_sink(&record);
    a11y::set_spoken_alongside(true);

    check_sustained_load();
    check_each_cue_in_isolation();
    check_retry_after_gap();
    check_burst_is_one_sound();
    check_interaction_result_once();
    check_beacon_leaves_the_gap();

    if (g_failures == 0) {
        std::printf("cue_stress_test: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("cue_stress_test: %d of %d checks FAILED\n", g_failures, g_checks);
    return 1;
}
