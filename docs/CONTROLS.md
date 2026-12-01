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

Seven commands exist, and every one is a pad button you choose:

| Command | Option | Default |
| --- | --- | --- |
| read the current screen: area, tile, objects, corridor lengths, puzzle, clock - and on a menu, list or bag, **every entry** plus the highlighted one | `read-key` | **L** |
| repeat the last utterance | `repeat-key` | **Select** (**R** on the naming screen, which uses Select to swap keyboard pages) |
| stop speech immediately | `stop-key` (held with the read button) | **Select** |
| save into the current state slot | `save-key` | none |
| load the current state slot | `load-key` | none |
| step to the next state slot | `next-slot-key` | none |
| open/close the spoken save-state sheet | `state-menu-key` | none |

**Every one of the seven is remappable, and every one can be mapped to nothing.**
Each option is a single pad button - `L`, `R`, `select`, `start`, `a`, `b` - or
`none` to switch that command off. They are declared in the spoken-interface
manifest next to the speech settings, editable in the game's Mods menu, and
persisted in `mods/state.toml`. The Android launcher's Spoken interface card
also offers every command binding; the voice engine and voice are additional
Android-only rows.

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
- If two single-press commands share a button, the first matching command in
  the decoder wins (save, load, next slot, then state menu); avoid duplicate
  bindings so no command becomes unreachable.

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
- **Save states can also be bound to the pad.** Save, load, next slot and the
  state sheet are off by default because their buttons also reach the game.
  Bind them on the launcher or in the Mods menu only if that trade-off works
  for your controller.

### What a button costs, and which ones to use

A command's button is also a game button. The runtime composes KEYINPUT from the
pad and a mod cannot mask a press out, so the game always hears it: **L reads the
screen and also pages a list**, **Select reads and also uses the registered item**,
and a command on A walks into a wall. That is why the shipped chords sit on L and
Select - the two buttons the field ignores when Button Mode is the default L=R -
and why anything you move onto a face button or Start is a deliberate trade.

For the pad's spare paddles, assign them in the controller's own configuration
(`keybinds.ini` `[player1]` pad bindings, or the vendor tool) to **L** and
**Select**. Those are the buttons the spoken layer already uses, so a paddle on L
reads the screen without you pressing anything on the face of the pad, and the
choice of chords above still applies.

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

- `src/accessibility/emerald_hotkeys.h` — the chord decoder and remappable
  command bindings (pure, tested by `tests/hotkeys_test.cpp`).
- `src/accessibility/emerald_a11y.cpp` — where the hotkey commands become
  `Action` requests.
- `src/accessibility/emerald_a11y.h` — the full action list, including the
  non-pad actions above.
- `gbarecomp/src/runtime/host_window.cpp` — keyboard defaults, `[player1]`
  overrides, rewind/fast-forward.
