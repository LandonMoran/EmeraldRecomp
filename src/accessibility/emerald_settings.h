// emerald_settings.h — the spoken interface's three options as plain data.
//
// The options live in the mod's own state (mods/state.toml) and every editor
// writes the same values:
//
//   game-text  on/off              speak the text the game prints
//   verbosity  everything/menus    everything = all printed text, menus = only
//                                  screens, menus, lists and battles
//   rate       slow/normal/fast    TextToSpeech rate multiplier
//
// On Android they are set on the launcher screen before play; the game's Mods
// menu edits the same values. There is no pad path: a button combination can
// never change how the game talks, so an accidental chord is harmless.
//
// Everything here is pure (no engine state, no allocation beyond a short
// string), so the value names and the persisted wording are unit-tested with
// g++ alone (tests/settings_test.cpp).
#pragma once

#include <cstdint>
#include <string>

#include "accessibility/emerald_host_keys.h"

namespace emerald::accessibility {

// The mod package and feature that own these options; the same identity the
// manifest and the Mods menu use.
constexpr const char* kSpokenUiPackage = "pokemon-emerald.accessibility.spoken-ui";
constexpr const char* kSpokenUiFeature = "spoken-ui";

// Option ids, exactly as
// mods/preloaded/packages/pokemon-emerald.accessibility.spoken-ui/1.0.0/
// manifest.toml spells them (tests/settings_test.cpp checks the manifest).
constexpr const char* kGameTextOption = "game-text";
constexpr const char* kDetailOption = "verbosity";
constexpr const char* kRateOption = "rate";

// The three pad commands are options too, so a player who needs a different
// button (or no button at all) can have one. Each value is a single GBA button
// name or "none"; `stop-key` is the button held together with the read button.
constexpr const char* kReadKeyOption = "read-key";
constexpr const char* kRepeatKeyOption = "repeat-key";
constexpr const char* kStopKeyOption = "stop-key";
constexpr const char* kSaveKeyOption = "save-key";
constexpr const char* kLoadKeyOption = "load-key";
constexpr const char* kNextSlotKeyOption = "next-slot-key";
constexpr const char* kStateMenuKeyOption = "state-menu-key";

// Host-key bindings, the interference-free layer: a keyboard key (or a paddle
// that emits one) drives the command without the game ever seeing a press.
constexpr const char* kReadHostOption = "read-host";
constexpr const char* kRepeatHostOption = "repeat-host";
constexpr const char* kStopHostOption = "stop-host";
constexpr const char* kSaveHostOption = "save-host";
constexpr const char* kLoadHostOption = "load-host";
constexpr const char* kNextSlotHostOption = "next-slot-host";
constexpr const char* kStateMenuHostOption = "state-menu-host";

// GBA KEYINPUT bits, active-high (the way a pad reports a press). Declared here
// so this header needs no engine include and stays testable with g++ alone;
// emerald_hotkeys.h static_asserts they match gbarecomp's key mask.
enum PadKey : std::uint16_t {
    kPadNone = 0x0000,
    kPadA = 0x0001,
    kPadB = 0x0002,
    kPadSelect = 0x0004,
    kPadStart = 0x0008,
    kPadRight = 0x0010,
    kPadLeft = 0x0020,
    kPadUp = 0x0040,
    kPadDown = 0x0080,
    kPadR = 0x0100,
    kPadL = 0x0200,
};

// Live values: what the layer does right now. `rate` indexes the manifest's
// slow / normal / fast choices.
struct SpokenSettings {
    bool read_game_text = true;
    bool detail_everything = true;
    int rate = 1;
    // Pad commands. kPadNone turns a command off; the read button is also the
    // second half of the stop chord, so turning it off turns stop off with it.
    std::uint16_t read_key = kPadL;
    std::uint16_t repeat_key = kPadSelect;
    std::uint16_t stop_key = kPadSelect;
    std::uint16_t save_key = kPadNone;
    std::uint16_t load_key = kPadNone;
    std::uint16_t next_slot_key = kPadNone;
    std::uint16_t state_menu_key = kPadNone;
    // Host keys (SDL scancode codes from emerald_host_keys.h, kHostNone off).
    int read_host = -1;
    int repeat_host = -1;
    int stop_host = -1;
    int save_host = -1;
    int load_host = -1;
    int next_slot_host = -1;
    int state_menu_host = -1;
};

inline const char* rate_value(int index) {
    switch (index) {
        case 0: return "slow";
        case 2: return "fast";
        default: return "normal";
    }
}

inline float rate_multiplier(int index) {
    switch (index) {
        case 0: return 0.8f;
        case 2: return 1.3f;
        default: return 1.0f;
    }
}

// Values written by the launcher (or by the Mods menu, or by an older profile)
// back into live settings. An absent value means "take the manifest default".
inline bool game_text_on(const char* value) {
    if (!value || !value[0]) return true;
    return !(value[0] == 'o' && value[1] == 'f' && value[2] == 'f' && !value[3]);
}

inline bool detail_everything(const char* value) {
    if (!value || !value[0]) return true;
    return std::string(value) != "menus";
}

// A button name as the manifest writes it. Anything unrecognised keeps the
// default rather than silently disabling a command, so a typo cannot leave a
// player with no way to read the screen.
inline std::uint16_t pad_key(const char* value, std::uint16_t fallback) {
    if (!value || !value[0]) return fallback;
    const std::string v(value);
    if (v == "none") return kPadNone;
    if (v == "L") return kPadL;
    if (v == "R") return kPadR;
    if (v == "select") return kPadSelect;
    if (v == "start") return kPadStart;
    if (v == "a") return kPadA;
    if (v == "b") return kPadB;
    return fallback;
}

// The name spoken for a bound button, so help text follows a remap.
inline const char* pad_key_name(std::uint16_t key) {
    switch (key) {
        case kPadL: return "L";
        case kPadR: return "R";
        case kPadSelect: return "Select";
        case kPadStart: return "Start";
        case kPadA: return "A";
        case kPadB: return "B";
        default: return "nothing";
    }
}

// Every value the launcher / Mods menu can hold, exactly as the manifest stores
// it. One struct so adopting a settings change is one call, and adding an
// option cannot leave one editor half-wired.
inline int rate_index(const char* value);  // defined below the value parsers

struct SpokenOptionValues {
    const char* game_text = nullptr;
    const char* detail = nullptr;
    const char* rate = nullptr;
    const char* read_key = nullptr;
    const char* repeat_key = nullptr;
    const char* stop_key = nullptr;
    const char* save_key = nullptr;
    const char* load_key = nullptr;
    const char* next_slot_key = nullptr;
    const char* state_menu_key = nullptr;
    const char* read_host = nullptr;
    const char* repeat_host = nullptr;
    const char* stop_host = nullptr;
    const char* save_host = nullptr;
    const char* load_host = nullptr;
    const char* next_slot_host = nullptr;
    const char* state_menu_host = nullptr;
};

// An unknown host-key name is treated as off rather than as another key: there
// is no shipped host binding to fall back to, and a typo must not steal a key.
inline int host_key_option(const char* value) {
    const int code = host_key_from_name(value);
    return code == kHostUnknown ? kHostNone : code;
}

inline SpokenSettings settings_from(const SpokenOptionValues& v) {
    SpokenSettings s;
    s.read_game_text = game_text_on(v.game_text);
    s.detail_everything = detail_everything(v.detail);
    s.rate = rate_index(v.rate);
    s.read_key = pad_key(v.read_key, kPadL);
    s.repeat_key = pad_key(v.repeat_key, kPadSelect);
    s.stop_key = pad_key(v.stop_key, kPadSelect);
    s.save_key = pad_key(v.save_key, kPadNone);
    s.load_key = pad_key(v.load_key, kPadNone);
    s.next_slot_key = pad_key(v.next_slot_key, kPadNone);
    s.state_menu_key = pad_key(v.state_menu_key, kPadNone);
    s.read_host = host_key_option(v.read_host);
    s.repeat_host = host_key_option(v.repeat_host);
    s.stop_host = host_key_option(v.stop_host);
    s.save_host = host_key_option(v.save_host);
    s.load_host = host_key_option(v.load_host);
    s.next_slot_host = host_key_option(v.next_slot_host);
    s.state_menu_host = host_key_option(v.state_menu_host);
    return s;
}

inline int rate_index(const char* value) {
    if (!value || !value[0]) return 1;
    const std::string v(value);
    if (v == "slow") return 0;
    if (v == "fast") return 2;
    return 1;
}

}  // namespace emerald::accessibility
