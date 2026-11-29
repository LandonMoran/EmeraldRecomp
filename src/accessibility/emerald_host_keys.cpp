// emerald_host_keys.cpp — the SDL half of the host-key bindings.
//
// Only this file knows about scancodes. The mod runs inside the game process,
// which already has SDL's video subsystem up, so SDL_GetKeyboardState is a
// plain read of the current host keyboard - no extra subsystem to initialise and
// nothing that touches the game's pad, its KEYINPUT, or its key bindings.

#include "accessibility/emerald_host_keys.h"

// Where a host keyboard exists, SDL is the reader. Android's shared shell always
// provides SDL2, and desktops that link it get the same path. A headless build
// (no SDL headers) still compiles: host binds are simply inert there, and the
// pad bindings in emerald_hotkeys.h are unaffected.
#if __has_include(<SDL2/SDL.h>)
#include <SDL2/SDL.h>
#define EMERALD_HOST_KEYS_SDL 1
#elif __has_include(<SDL.h>)
#include <SDL.h>
#define EMERALD_HOST_KEYS_SDL 1
#endif

namespace emerald::accessibility {

#if !defined(EMERALD_HOST_KEYS_SDL)

bool host_key_down(int) { return false; }

#else
namespace {

// One scancode per HostKeyCode, in order (the header's name table is the same
// order).
constexpr int kScancodes[kHostCount] = {
    SDL_SCANCODE_F1,        SDL_SCANCODE_F2,         SDL_SCANCODE_F3,
    SDL_SCANCODE_F4,        SDL_SCANCODE_F5,         SDL_SCANCODE_F6,
    SDL_SCANCODE_F7,        SDL_SCANCODE_F8,         SDL_SCANCODE_F9,
    SDL_SCANCODE_F10,       SDL_SCANCODE_F11,        SDL_SCANCODE_F12,
    SDL_SCANCODE_INSERT,    SDL_SCANCODE_HOME,       SDL_SCANCODE_END,
    SDL_SCANCODE_PAGEUP,    SDL_SCANCODE_PAGEDOWN,   SDL_SCANCODE_BACKSPACE,
    SDL_SCANCODE_TAB,
};

}  // namespace

bool host_key_down(int code) {
    if (code < 0 || code >= kHostCount) return false;
    const Uint8* state = SDL_GetKeyboardState(nullptr);
    if (!state) return false;
    return state[kScancodes[code]] != 0;
}

#endif  // EMERALD_HOST_KEYS_SDL

}  // namespace emerald::accessibility
