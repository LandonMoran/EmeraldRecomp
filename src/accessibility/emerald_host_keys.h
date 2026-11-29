// emerald_host_keys.h — host keyboard bindings for the spoken commands.
//
// The pad commands in emerald_hotkeys.h have one unavoidable problem: every GBA
// button is also a game button, so a command bound to one is heard by the game
// too. A host key is not: SDL delivers a keyboard key to the host, the runtime
// never turns it into KEYINPUT, and the game cannot see it. That is the
// interference-free layer, and it is where a controller's paddles belong - most
// pads let a paddle emit a keyboard key (Steam Input, reWASD, the vendor tool),
// so a paddle mapped to F1 reads the screen without pressing anything the game
// reacts to.
//
// The parser and the edge detector are pure (no SDL, no engine), so
// tests/host_keys_test.cpp exercises them with g++ alone; emerald_host_keys.cpp
// maps a code to an SDL scancode and reads the keyboard state.
#pragma once

#include <cstdint>

namespace emerald::accessibility {

constexpr int kHostNone = -1;     // not bound
constexpr int kHostUnknown = -2;  // a name that is not in the table

// The keys a command may be bound to. Codes are ours, not SDL's, so this header
// needs no SDL include.
enum HostKeyCode : int {
    kHostF1 = 0,
    kHostF2,
    kHostF3,
    kHostF4,
    kHostF5,
    kHostF6,
    kHostF7,
    kHostF8,
    kHostF9,
    kHostF10,
    kHostF11,
    kHostF12,
    kHostInsert,
    kHostHome,
    kHostEnd,
    kHostPageUp,
    kHostPageDown,
    kHostBackspace,
    kHostTab,
    kHostCount
};

// The names, in HostKeyCode order. Only the names live here; the scancodes stay
// in the .cpp, so the parser is testable without SDL.
struct HostKeyName {
    const char* name;
    int code;
};

inline constexpr HostKeyName kHostKeyNames[kHostCount] = {
    {"f1", kHostF1},       {"f2", kHostF2},       {"f3", kHostF3},
    {"f4", kHostF4},       {"f5", kHostF5},       {"f6", kHostF6},
    {"f7", kHostF7},       {"f8", kHostF8},       {"f9", kHostF9},
    {"f10", kHostF10},     {"f11", kHostF11},     {"f12", kHostF12},
    {"insert", kHostInsert}, {"home", kHostHome},   {"end", kHostEnd},
    {"pageup", kHostPageUp}, {"pagedown", kHostPageDown},
    {"backspace", kHostBackspace}, {"tab", kHostTab},
};

// Option value ("f1", "pageup", "none") to a code. Absent or "none" is
// kHostNone; anything unrecognised is kHostUnknown so the caller can switch the
// binding off rather than steal some other key.
inline int host_key_from_name(const char* name) {
    if (!name || !name[0]) return kHostNone;
    if (name[0] == 'n' && name[1] == 'o' && name[2] == 'n' && name[3] == 'e' && !name[4])
        return kHostNone;
    for (const HostKeyName& key : kHostKeyNames) {
        int i = 0;
        while (key.name[i] && key.name[i] == name[i]) ++i;
        if (!key.name[i] && !name[i]) return key.code;
    }
    return kHostUnknown;
}

// The option value for a code, for help text and for writing settings back.
inline const char* host_key_name(int code) {
    for (const HostKeyName& key : kHostKeyNames) {
        if (key.code == code) return key.name;
    }
    return "none";
}

// True while that key is held. Compiled only where SDL is; on a platform with
// no host keyboard it stays false, so a host bind is simply inert there.
bool host_key_down(int code);

// Rising-edge detection over the command slots, so holding a key acts once.
// Slot order is the caller's (see emerald_a11y.cpp): read, repeat, stop, save,
// load, next slot, state menu.
struct HostKeyEdges {
    static constexpr int kSlots = 7;
    std::uint32_t prev = 0;

    // Returns a bitmask of the bound slots that went down this frame.
    std::uint32_t poll(const int codes[kSlots], const bool down[kSlots]) {
        std::uint32_t now = 0;
        for (int i = 0; i < kSlots; ++i) {
            if (codes[i] >= 0 && down[i]) now |= 1u << i;
        }
        const std::uint32_t edges = now & ~prev;
        prev = now;
        return edges;
    }

    void reset() { prev = 0; }
};

}  // namespace emerald::accessibility
