// tests/hotkeys_test.cpp — the pad command decoder (emerald_hotkeys.h).
//
// A physical pad never lands two presses on the same frame, so every chord has
// to survive staggered presses: Select then L stops, L then Select held opens
// the spoken settings, Select alone repeats. These cases pin that down without
// a pad, an emulator or text to speech.
#include "accessibility/emerald_hotkeys.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

using emerald::accessibility::Hotkey;
using emerald::accessibility::HotkeyTracker;

namespace {

constexpr std::uint16_t kA = gbarecomp::kGbaKeyA;
constexpr std::uint16_t kL = gbarecomp::kGbaKeyL;
constexpr std::uint16_t kR = gbarecomp::kGbaKeyR;
constexpr std::uint16_t kSelect = gbarecomp::kGbaKeySelect;
constexpr std::uint16_t kStart = gbarecomp::kGbaKeyStart;
constexpr std::uint16_t kB = gbarecomp::kGbaKeyB;

void require(bool pass, const char* message) {
    if (!pass) {
        std::fprintf(stderr, "hotkeys: %s\n", message);
        std::exit(1);
    }
}

// One guest frame with `held` down (active-high, as a pad reports it).
Hotkey frame(HotkeyTracker& tracker, std::uint16_t held, bool naming = false) {
    return tracker.poll(static_cast<std::uint16_t>(~held & HotkeyTracker::kMask), naming);
}

// Poll a held combination until something fires, returning the frame offset
// (1-based) or -1. Fails the test if anything other than `expect` fires.
int wait_for(HotkeyTracker& tracker, std::uint16_t held, Hotkey expect, int limit,
             bool naming = false) {
    for (int i = 1; i <= limit; ++i) {
        const Hotkey got = frame(tracker, held, naming);
        if (got == Hotkey::None) continue;
        require(got == expect, "unexpected command while holding");
        return i;
    }
    return -1;
}

}  // namespace

int main() {
    {   // L reads once per press; holding it does not repeat the read.
        HotkeyTracker t;
        require(frame(t, kL) == Hotkey::Read, "L must read");
        for (int i = 0; i < 30; ++i)
            require(frame(t, kL) == Hotkey::None, "held L must stay silent");
        require(frame(t, 0) == Hotkey::None, "releasing L must stay silent");
        require(frame(t, kL) == Hotkey::Read, "L again must read");
    }
    {   // Select alone is the repeat, delivered on release.
        HotkeyTracker t;
        require(frame(t, kSelect) == Hotkey::None, "Select waits for the chord");
        require(frame(t, 0) == Hotkey::Repeat, "Select alone repeats on release");
        require(frame(t, 0) == Hotkey::None, "the repeat fires once");
    }
    {   // Select then L (a real pad's staggered presses) stops, never repeats.
        HotkeyTracker t;
        require(frame(t, kSelect) == Hotkey::None, "Select waits");
        require(frame(t, kSelect | kL) == Hotkey::Stop, "Select then L stops");
        require(frame(t, kSelect | kL) == Hotkey::None, "the stop fires once");
        require(frame(t, kSelect) == Hotkey::None, "nothing is left pending");
        require(frame(t, 0) == Hotkey::None, "no repeat after a stop");
    }
    {   // Both arriving on one frame is the stop chord.
        HotkeyTracker t;
        require(frame(t, kSelect | kL) == Hotkey::Stop, "simultaneous chord stops");
        // Resting on the stop chord must not repeat or do anything else.
        for (int i = 0; i < 60; ++i)
            require(frame(t, kSelect | kL) == Hotkey::None,
                    "a held stop chord stays silent");
    }
    {   // Holding Select past the window repeats without waiting for release.
        HotkeyTracker t;
        require(frame(t, kSelect) == Hotkey::None, "Select waits");
        require(wait_for(t, kSelect, Hotkey::Repeat, HotkeyTracker::kChordFrames) ==
                    HotkeyTracker::kChordFrames,
                "held Select repeats once, after the chord window");
        require(frame(t, kSelect) == Hotkey::None, "held Select does not repeat again");
        require(frame(t, 0) == Hotkey::None, "releasing after a held repeat is silent");
    }
    {   // Naming: Select belongs to the game, so R is the modifier there.
        HotkeyTracker t;
        require(frame(t, kSelect, true) == Hotkey::None, "naming: Select is the game's");
        require(frame(t, kSelect | kR, true) == Hotkey::None, "naming: R waits for the chord");
        require(frame(t, kSelect | kR | kL, true) == Hotkey::Stop, "naming: R then L stops");
        HotkeyTracker u;
        require(frame(u, kR, true) == Hotkey::None, "naming: R waits");
        require(frame(u, 0, true) == Hotkey::Repeat, "naming: R alone repeats");
        require(frame(u, kL, true) == Hotkey::Read, "naming: L still reads");
    }
    {   // A pad held from before the layer starts is not a fresh press.
        HotkeyTracker t;
        t.reset(static_cast<std::uint16_t>(~kL & HotkeyTracker::kMask));
        require(frame(t, kL) == Hotkey::None, "held L at start is not a press");
        require(frame(t, 0) == Hotkey::None, "releasing it is silent");
        require(frame(t, kL) == Hotkey::Read, "L pressed after the start reads");
    }
    {   // Nothing pressed during play can change a setting: L and Select
        // held together repeat the last utterance and nothing else.
        HotkeyTracker t;
        require(frame(t, kL) == Hotkey::Read, "L first reads the screen");
        require(frame(t, kL | kSelect) == Hotkey::None, "L then Select waits");
        require(wait_for(t, kL | kSelect, Hotkey::Repeat,
                         HotkeyTracker::kChordFrames + 4) ==
                    HotkeyTracker::kChordFrames,
                "holding both repeats the last utterance");
        for (int i = 0; i < 60; ++i)
            require(frame(t, kL | kSelect) == Hotkey::None,
                    "however long it is held, it does nothing else");
    }
    {   // A chord already down at start is not a press.
        HotkeyTracker t;
        t.reset(static_cast<std::uint16_t>(~(kL | kSelect) & HotkeyTracker::kMask));
        for (int i = 0; i < 60; ++i)
            require(frame(t, kL | kSelect) == Hotkey::None,
                    "a held-at-start chord does nothing");
        require(frame(t, 0) == Hotkey::None, "releasing the held chord is silent");
    }
    {   // Gameplay keys never produce a command on their own.
        HotkeyTracker t;
        for (int i = 0; i < 5; ++i)
            require(frame(t, kA) == Hotkey::None, "A belongs to the game");
    }
    {   // A remap moves every command: Start reads, B repeats, A+Start stops.
        HotkeyTracker t;
        t.set_binds({emerald::accessibility::kPadStart, emerald::accessibility::kPadB,
                     emerald::accessibility::kPadA});
        require(frame(t, kL) == Hotkey::None, "the old read key is free after a remap");
        require(frame(t, kStart) == Hotkey::Read, "the new read key reads");
        require(frame(t, 0) == Hotkey::None, "release");
        require(frame(t, kA) == Hotkey::None, "stop is a chord, not a press");
        for (int i = 0; i < HotkeyTracker::kChordFrames; ++i)
            require(frame(t, kA) == Hotkey::None, "holding the stop button alone is silent");
        require(frame(t, 0) == Hotkey::None, "releasing the stop button is silent");
        require(frame(t, kA | kStart) == Hotkey::Stop, "stop button then read stops");
        require(frame(t, 0) == Hotkey::None, "release");
        require(frame(t, kB) == Hotkey::None, "repeat waits for the release");
        require(frame(t, 0) == Hotkey::Repeat, "the new repeat key repeats");
        require(frame(t, kSelect) == Hotkey::None, "the old repeat key is free");
    }
    {   // A launcher lets read and stop share a button. One button cannot be
        // both halves of a chord, and the spoken help already omits the stop
        // chord in that case, so the press must read — not stop. Before this
        // guard the read key was dead: every press became Stop.
        HotkeyTracker t;
        emerald::accessibility::HotkeyBinds b;
        b.read = kSelect;
        b.repeat = kR;
        b.stop = kSelect;   // same button as read
        t.set_binds(b);
        require(frame(t, kSelect) == Hotkey::Read,
                "read wins when stop shares its button");
        require(frame(t, 0) == Hotkey::None, "releasing the shared button is silent");
        t.set_binds({kSelect, kR, kR});
        require(frame(t, kR) == Hotkey::None, "a distinct stop button held waits");
        require(frame(t, kR | kSelect) == Hotkey::Stop,
                "a stop button of its own still completes the chord");
    }
    {   // Mapping a command to nothing switches it off, leaving the others alone.
        HotkeyTracker t;
        t.set_binds({emerald::accessibility::kPadNone, emerald::accessibility::kPadSelect,
                     emerald::accessibility::kPadSelect});
        for (int i = 0; i < 30; ++i)
            require(frame(t, kL) == Hotkey::None, "read off means L reads nothing");
        require(frame(t, kSelect) == Hotkey::None, "repeat still waits");
        require(frame(t, 0) == Hotkey::Repeat, "repeat still works with read off");
        // With read off there is no chord to complete, so the stop button on its
        // own is just the repeat key, never a stop.
        for (int i = 0; i < HotkeyTracker::kChordFrames; ++i)
            require(frame(t, kL | kSelect) == Hotkey::None,
                    "read off means no stop chord, only a wait");
        require(frame(t, kL | kSelect) == Hotkey::Repeat,
                "holding L with the stop button repeats rather than stopping");

        HotkeyTracker r;
        r.set_binds({emerald::accessibility::kPadL, emerald::accessibility::kPadNone,
                     emerald::accessibility::kPadNone});
        for (int i = 0; i < 30; ++i)
            require(frame(r, kSelect) == Hotkey::None, "repeat off means Select is silent");
        require(frame(r, kL) == Hotkey::Read, "read still works with repeat off");
        require(frame(r, 0) == Hotkey::None, "release");
        require(frame(r, kL | kSelect) == Hotkey::Read, "no stop chord when stop is off");
    }
    {   // A Select bind still moves to R on the naming screen, and a custom one
        // is left where the player put it.
        HotkeyTracker t;
        require(frame(t, kSelect, true) == Hotkey::None, "Select waits on naming");
        require(frame(t, 0, true) == Hotkey::None, "release");
        require(frame(t, kR, true) == Hotkey::None, "R is the stop button on naming");
        require(frame(t, kR | kL, true) == Hotkey::Stop, "R then L stops on naming");

        HotkeyTracker u;
        u.set_binds({emerald::accessibility::kPadL, emerald::accessibility::kPadB,
                     emerald::accessibility::kPadB});
        require(frame(u, kB, true) == Hotkey::None, "a custom repeat key waits on naming");
        require(frame(u, 0, true) == Hotkey::Repeat, "and repeats on naming");
    }
    {   // Save-state commands are off until bound, then fire once per press.
        HotkeyTracker off;
        for (int i = 0; i < 5; ++i)
            require(frame(off, kStart) == Hotkey::None, "save is unbound by default");
        for (int i = 0; i < 5; ++i)
            require(frame(off, kA) == Hotkey::None, "load is unbound by default");

        HotkeyTracker t;
        t.set_binds({kL, kSelect, kSelect, kStart, kA, kB, kR});
        require(frame(t, kStart) == Hotkey::SaveState, "the save key saves");
        require(frame(t, kStart) == Hotkey::None, "a held save key saves once");
        require(frame(t, 0) == Hotkey::None, "release");
        require(frame(t, kA) == Hotkey::LoadState, "the load key loads");
        require(frame(t, kB) == Hotkey::NextSlot, "the next-slot key steps");
        require(frame(t, kR) == Hotkey::StateMenu, "the menu key opens");
        require(frame(t, kL) == Hotkey::Read, "read still works beside them");
        require(frame(t, 0) == Hotkey::None, "release");
    }
    {   // A pending repeat is not lost when a state key is pressed.
        HotkeyTracker t;
        t.set_binds({kL, kSelect, kSelect, emerald::accessibility::kPadA,
                     emerald::accessibility::kPadNone, emerald::accessibility::kPadNone,
                     emerald::accessibility::kPadNone});
        require(frame(t, kSelect) == Hotkey::None, "repeat waits");
        require(frame(t, kSelect | kA) == Hotkey::SaveState, "the state key fires");
        require(wait_for(t, kSelect, Hotkey::Repeat, HotkeyTracker::kChordFrames + 1) > 0,
                "then the held repeat still arrives");
        require(frame(t, 0) == Hotkey::None, "release is silent");
    }
    {   // A rebind mid-hold drops the pending repeat instead of firing it later.
        HotkeyTracker t;
        require(frame(t, kSelect) == Hotkey::None, "repeat waits");
        t.set_binds({emerald::accessibility::kPadL, emerald::accessibility::kPadStart,
                     emerald::accessibility::kPadSelect});
        require(frame(t, kSelect) == Hotkey::None, "the dropped press never fires");
        require(frame(t, 0) == Hotkey::None, "release after a rebind is silent");
    }
    std::printf("hotkeys: ok\n");
    return 0;
}
