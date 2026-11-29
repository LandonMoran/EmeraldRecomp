# Controls: what the game reads and what the spoken layer adds

Everything below is read out of this repository: the game's own input handling in
`third_party/pokeemerald/src/`, the spoken layer in `src/accessibility/`, and the
runtime's host bindings in `gbarecomp/src/runtime/host_window.cpp`. Nothing here
is remembered from the retail manual.

## The pad

The Game Boy Advance pad the game is written against has seven inputs:

```
D-pad    up, down, left, right
A  B  Start  Select  L  R
```

## What Emerald itself binds

| Input | In the field | In menus | In battle |
| --- | --- | --- | --- |
| D-pad | walk (hold to keep walking) | move the cursor | move the cursor |
| A | talk, read a sign, pick up, confirm | confirm | confirm |
| B | cancel, and hold it while walking to run | back out | back out |
| Start | open the field menu (Pokédex, Pokémon, Bag, Pokénav, Trainer Card, Save, Option, Exit) | — | — |
| Select | use the registered item (`field_control_avatar.c`: `pressedSelectButton`) | swaps the keyboard page on the naming screen | in the FIGHT menu it opens "switch which move?" and starts move reordering (`battle_controller_player.c`, `HandleMoveSwitching`) |
| L / R | nothing, unless the game's Button Mode option says otherwise | page left / right when **Button Mode = L=R** (the default, `OPTIONS_BUTTON_MODE_LR`) | same page switching |

Two option-driven changes to L (`src/main.c`):

- **Button Mode = L=A**: L sends A, so L talks and confirms in the field.
- **Button Mode = L=R** (default): L and R page through lists.

The game reads no other combination, and it has no in-game rebinding: the pad
mapping is the host's, not the game's.

## What the spoken layer adds

The spoken interface is **pad-only by design** — no keyboard, no touch menu, no
second screen. It sits on the two inputs the field does not need:

Every command has **two** bindings: a pad button (which the game also sees) and a host
key (which it never sees).

| Command | Pad option (default) | Host option (default) |
| --- | --- | --- |
| read the current screen: area, tile, objects, corridor lengths, puzzle, clock | `read-key` (**L**) | `read-host` (none) |
| repeat the last utterance | `repeat-key` (**Select**; **R** on the naming screen, which uses Select to swap keyboard pages) | `repeat-host` (none) |
| stop speech immediately | `stop-key` (**Select**, held with the read button) | `stop-host` (none) |
| save into the current state slot | `save-key` (none) | `save-host` (none) |
| load the current state slot | `load-key` (none) | `load-host` (none) |
| step to the next state slot | `next-slot-key` (none) | `next-slot-host` (none) |
| open/close the spoken save-state sheet | `state-menu-key` (none) | `state-menu-host` (none) |

**Every one of the three is remappable, and every one can be mapped to nothing.**
Each option is a single button - `L`, `R`, `select`, `start`, `a`, `b` - or
`none` to switch that command off. They are declared in the spoken-interface
manifest next to the speech settings, editable in the game's Mods menu, and
persisted in `mods/state.toml`. (The Android launcher's spoken-interface card
still shows only the three speech options - read game text, detail, rate - so on
Android the button binds are changed in the Mods menu.)

```toml
[[feature]]
package_id = "pokemon-emerald.accessibility.spoken-ui"
id = "spoken-ui"

[feature.values]
read-key = "start"
repeat-key = "b"
stop-key = "a"
```

What the combinations mean after a remap:

- The read button reads. The stop chord is the stop button **then** the read
  button, in that order.
- `none` on `read-key` switches reading **and** the stop chord off, since stop
  needs a read press to complete; `repeat-key` keeps working unless it is also
  `none`.
- `none` on `repeat-key` makes that button do nothing - pressing it is silent.
- `none` on `stop-key` removes only the stop chord; reading and repeat stay.
- A Select binding moves to **R** on the naming screen automatically (that
  screen uses Select itself); a custom binding stays where the player put it.
- An unrecognised value keeps the shipped default rather than switching a
  command off, so a typo cannot leave a player with no way to read.
- If read and repeat are set to the same button, read wins; the repeat never
  fires, and the greeting says so by naming the same button for both.

Details that matter when using it:

- The chord is **ordered, not simultaneous**. A physical pad never lands two
  presses on the same frame, so Select first and L second is the stop chord; L
  on its own reads at once.
- Select alone waits about **170 ms** (10 frames) before repeating. Press L
  inside that window and the pending repeat is dropped in favour of stop.
- These are added to the pad, not swapped in: the game still receives every
  press, because the runtime composes KEYINPUT from the host and synthesised
  keys and cannot mask one out. That is why the layer only claims L and Select
  (and R on the naming screen) — the field never needs them for play.
- **Settings are deliberately not a pad chord.** Read-text, detail, rate and
  the three button binds live in the launcher (Android) or the game's own Mods
  menu, so no accidental press while playing can change how the game talks or
  which button reads it.
- **Save states are not a pad chord either.** They are the spoken state sheet and
  the numbered slots, driven by the launcher/companion actions
  (`StateMenu`, `SaveState`, `LoadState`, `NextStateSlot` in
  `src/accessibility/emerald_a11y.h`), not by the pad.

### Why there are two bindings, and where the paddles go

A pad binding is heard by the game. The runtime composes KEYINPUT from the host's
buttons, and a mod cannot mask one out, so **L reads the screen and also pages a
list**, **Select reads and also uses the registered item**, and a command mapped to
A walks into a wall. That is fine for the shipped chords, which sit on the two
buttons the field ignores, and it is why the defaults are what they are.

A **host key is different**. SDL delivers it to the host; the runtime never turns it
into a GBA press; the game cannot see it. So `read-host = "f1"` reads the screen
without moving, talking, paging or opening anything.

That is where a pad's extra paddles belong. Most pad tools (Steam Input, reWASD,
the vendor's own software) let a paddle emit a keyboard key, so bind the paddles to
`f1`, `f2`, `f3`, `f4` on the host and set:

```toml
[feature.values]
read-key = "none"          # take them off the shared buttons entirely
read-host = "f1"
repeat-key = "none"
repeat-host = "f2"
stop-key = "none"
stop-host = "f3"
state-menu-key = "none"
state-menu-host = "f4"
```

Now four paddles drive the spoken interface and **no game button is touched at
all** - the face buttons, Start, Select, L and R stay entirely the game's. With the
`-key` options at `none`, nothing on the pad can trigger speech either, so a fight
and a menu are played exactly as the cartridge plays them.

Host keys are `none`, `f1`-`f12`, `insert`, `home`, `end`, `pageup`, `pagedown`,
`backspace` and `tab`. On a build with no SDL (a headless build) there is no host
keyboard to read, so host binds are inert there and the pad binds still work; on
Android and on desktops with SDL they work, and a paddle that emits a key counts.

## Host keyboard and gamepad (desktop)

The runtime's defaults (`gbarecomp/src/runtime/host_window.cpp`), overridable in
`keybinds.ini` under `[player1]`:

| GBA | Keyboard |
| --- | --- |
| A | X |
| B | Z |
| Start | Return |
| Select | Right Shift |
| D-pad | arrow keys |
| L | C |
| R | V |

Assist tools, on by default: **1** rewinds, **2** fast-forwards (keyboard);
on a gamepad, the left and right triggers do the same. Pad buttons and axes are
rebindable per controller (`pad_buttons` / `pad_axes` in the same `[player1]`
section).

## Where to look in the code

- `src/accessibility/emerald_hotkeys.h` — the chord decoder, and why only L and
  Select are used (pure, tested by `tests/hotkeys_test.cpp`).
- `src/accessibility/emerald_a11y.cpp` — where `Hotkey::Read/Repeat/Stop` become
  `Action::ReadStatus/Repeat/StopSpeech`.
- `src/accessibility/emerald_a11y.h` — the full action list, including the
  non-pad actions above.
- `gbarecomp/src/runtime/host_window.cpp` — keyboard defaults, `[player1]`
  overrides, rewind/fast-forward.
