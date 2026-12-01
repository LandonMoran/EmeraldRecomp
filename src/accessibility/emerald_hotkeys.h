// emerald_hotkeys.h — pad commands for the spoken interface.
//
// Every spoken command can be assigned a pad button: no keyboard, no TalkBack,
// no visual menu. The runtime composes KEYINPUT as host AND synthesized keys,
// so a hotkey cannot be masked out of the game. The shipped defaults use the
// otherwise-unused L and Select buttons:
//
//   L                              read the current screen
//   Select (R while naming)        repeat the last utterance
//   Select first, then L           stop speech
//
// Settings are deliberately *not* pad commands. They are configured on the
// launcher (Android) or in the game's own Mods menu, never while playing.
//
// A physical pad never lands two presses on the same frame, so the stop chord is
// told apart by order and by a hold, never by simultaneity:
//
//   * Select alone is remembered for a short window instead of firing at once:
//     L inside the window turns the press into "stop speech" and drops the
//     pending repeat, while letting go (or holding past the window) repeats.
//   * L alone reads immediately.
//
// The decoder is pure (no engine state, no allocation) so the staggered-press
// rules are tested without a pad: tests/hotkeys_test.cpp.
#pragma once

#include <cstdint>

#include "accessibility/emerald_settings.h"
#include "input_synth.h"

namespace emerald::accessibility {

static_assert(static_cast<int>(kPadA) == static_cast<int>(gbarecomp::kGbaKeyA) &&
                  static_cast<int>(kPadB) == static_cast<int>(gbarecomp::kGbaKeyB) &&
                  static_cast<int>(kPadSelect) == static_cast<int>(gbarecomp::kGbaKeySelect) &&
                  static_cast<int>(kPadStart) == static_cast<int>(gbarecomp::kGbaKeyStart) &&
                  static_cast<int>(kPadL) == static_cast<int>(gbarecomp::kGbaKeyL) &&
                  static_cast<int>(kPadR) == static_cast<int>(gbarecomp::kGbaKeyR),
              "pad key bits must match the runtime's GBA key mask");

enum class Hotkey : int {
    None = 0,
    Read,       // read button (L by default): read the current screen
    Repeat,     // repeat button (Select by default): repeat the last utterance
    Stop,       // stop button held with the read button: silence immediately
    SaveState,  // unbound by default: save into the current slot
    LoadState,  // unbound by default: load the current slot
    NextSlot,   // unbound by default: step the slot and say which
    StateMenu,  // unbound by default: open/close the spoken state sheet
};

// Which pad button runs each command. `kPadNone` turns a command off, so a
// player who needs L or Select for something else - or who wants the interface
// silent - can map the command to nothing. Defaults are the shipped chord.
struct HotkeyBinds {
    std::uint16_t read = kPadL;
    std::uint16_t repeat = kPadSelect;
    std::uint16_t stop = kPadSelect;
    // The rest are off unless a player binds them: they are not needed to play
    // a game by ear, and every button they take is a button the game reads too.
    std::uint16_t save = kPadNone;
    std::uint16_t load = kPadNone;
    std::uint16_t next_slot = kPadNone;
    std::uint16_t state_menu = kPadNone;
};

class HotkeyTracker {
public:
    static constexpr std::uint16_t kMask = gbarecomp::kGbaKeyAll;
    // ~170 ms at 60 frames/s: long enough for a second thumb to reach L, short
    // enough that a repeat does not feel like a dropped press.
    static constexpr int kChordFrames = 10;

    // Seed with the host's current key state so a button already held when the
    // layer starts (or restarts) is not read as a fresh press.
    // Binds may be changed at any time (a setting change mid-session); a
    // command that was waiting on a release is dropped rather than firing later
    // against a button the player has since rebound.
    void set_binds(HotkeyBinds binds) {
        binds_ = binds;
        waiting_ = false;
    }

    const HotkeyBinds& binds() const { return binds_; }

    void reset(std::uint16_t host) {
        host_ = static_cast<std::uint16_t>(host & kMask);
        waiting_ = false;
        waited_ = 0;
    }

    // Once per guest frame. `host` is the pad's own key state, active-low and
    // before synthesis. `naming` selects the naming screen's modifier.
    Hotkey poll(std::uint16_t host, bool naming) {
        const std::uint16_t pressed = static_cast<std::uint16_t>(~host & kMask);
        const std::uint16_t was_pressed = static_cast<std::uint16_t>(~host_ & kMask);
        const std::uint16_t edge = static_cast<std::uint16_t>(pressed & ~was_pressed);
        host_ = static_cast<std::uint16_t>(host & kMask);
        // The naming screen reads Select itself (it swaps the keyboard page), so
        // a command still on its shipped Select key moves to R, which that
        // screen ignores.
        std::uint16_t repeat_key = binds_.repeat;
        std::uint16_t stop_key = binds_.stop;
        if (naming) {
            if (repeat_key == kPadSelect) repeat_key = kPadR;
            if (stop_key == kPadSelect) stop_key = kPadR;
        }

        if (binds_.read != kPadNone) {
            // A chord needs two different buttons. When read and stop share one
            // (a launcher choice: read=Select with the default stop=Select),
            // the held button is the read button itself, so treating it as a
            // chord made every press a Stop and the screen could never be
            // read. Read wins; stop is unavailable until it is given its own
            // button, which is what controller_hotkeys_help() already says.
            // If both read and stop keys are pressed on the same frame (simultaneous
            // press, possible via synthetic input/TCP), the order is ambiguous.
            // Treat simultaneous press as Read, not Stop.
            const bool read_edge = (edge & binds_.read) != 0;
            const bool stop_edge = stop_key != kPadNone && stop_key != binds_.read && (edge & stop_key) != 0;
            if (read_edge && stop_edge) {
                // Simultaneous press: order ambiguous, Read wins
                waiting_ = false;
                return Hotkey::Read;
            }
            if (read_edge && stop_key != kPadNone &&
                stop_key != binds_.read && (pressed & stop_key)) {
                waiting_ = false;                       // stop button, then read
                return Hotkey::Stop;
            }
            if (read_edge) {
                waiting_ = false;
                return Hotkey::Read;
            }
        }
        // Single-press commands. They never take part in the repeat wait, so a
        // pending repeat still fires on release.
        const auto pressed_one = [&](std::uint16_t key) {
            return key != kPadNone && (edge & key) != 0;
        };
        if (pressed_one(binds_.save)) return Hotkey::SaveState;
        if (pressed_one(binds_.load)) return Hotkey::LoadState;
        if (pressed_one(binds_.next_slot)) return Hotkey::NextSlot;
        if (pressed_one(binds_.state_menu)) return Hotkey::StateMenu;

        if (repeat_key == kPadNone) {                   // repeat turned off
            waiting_ = false;
            return Hotkey::None;
        }
        if (edge & repeat_key) {                        // repeat alone: hold on
            waiting_ = true;
            waited_ = 0;
            return Hotkey::None;
        }
        if (!waiting_) return Hotkey::None;
        if ((pressed & repeat_key) == 0) {              // released alone: repeat
            waiting_ = false;
            return Hotkey::Repeat;
        }
        if (++waited_ >= kChordFrames) {                // held past the window
            waiting_ = false;
            return Hotkey::Repeat;
        }
        return Hotkey::None;
    }

private:
    HotkeyBinds binds_;
    std::uint16_t host_ = kMask;
    bool waiting_ = false;
    int waited_ = 0;
};

}  // namespace emerald::accessibility
