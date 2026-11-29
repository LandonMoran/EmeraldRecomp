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

| Chord | Command |
| --- | --- |
| **L** | read the current screen (the whole read key: area, tile, objects, corridor lengths, puzzle, clock) |
| **Select** | repeat the last utterance (on the naming screen: **R**, because that screen uses Select to swap keyboard pages) |
| **Select, then L** | stop speech immediately |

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
- **Settings are deliberately not a pad chord.** Read-text, detail and rate live
  in the launcher (Android) or the game's own Mods menu, so no accidental press
  while playing can change how the game talks.
- **Save states are not a pad chord either.** They are the spoken state sheet and
  the numbered slots, driven by the launcher/companion actions
  (`StateMenu`, `SaveState`, `LoadState`, `NextStateSlot` in
  `src/accessibility/emerald_a11y.h`), not by the pad.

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
