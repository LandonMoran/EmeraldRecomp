# Spoken interface

EmeraldRecomp can be played entirely by ear. The **Spoken Interface** feature
reads the game aloud — screens, menus and their items, list entries, dialogue,
battle messages and battle choices — through Android's own text-to-speech
engine inside the game, with no screen reader required.

There is deliberately **no accessibility node tree over the running game**.
With a tree in place, TalkBack owns the controls: the pad, the keyboard and
touches move accessibility focus instead of reaching the game, so a player
holding a controller cannot play. The game screen is hidden from accessibility
services and the game speaks for itself. The setup screen *before* the game is
a different activity of stock Android widgets, and TalkBack reads and drives it
normally — that is where a screen reader is wanted.

It is the accessibility principle of the Melee accessibility mod applied here:
the game keeps running exactly as it does for everyone else, a read-only layer
watches its state, and everything the player would see is spoken in the game's
own words.

> **Verification status.** This document describes the implementation in this
> repository. The engine checkout (`gbarecomp`) and the Android shell are
> submodules, so the layer was not compiled or run as part of writing it; see
> [Testing](#testing) for the checks to run on a machine with the engine.

## Speech: Android text-to-speech

Everything the Spoken Interface says is spoken by Android's `TextToSpeech`
engine — one instance owned by the game, with the game's own queue,
interruption and speech rate. It is the only path: no line depends on a screen
reader being installed, enabled, or attached, and no line is announced as an
accessibility event. TalkBack on or off changes nothing about the game's voice
or about where the controls go.

The voice itself is brought up so it cannot be lost to start-up timing:

* the engine is created when the activity attaches, **not** when the SDL view
tree appears, and hiding the game screen from accessibility services retries
by itself;
* lines produced while the engine is still starting are queued (newest kept,
bounded by count and length) and spoken as soon as it is ready;
* if the platform reports the engine unavailable the layer retries once and
logs, and a device with no voice for the chosen language falls back to US
English and then to its own language, so speech is never lost;
* a failed native bridge attach is retried from the frame loop (up to eight
times, two seconds apart), so an attach that raced the view cannot leave the
whole run silent.

Speech rate is the **Speech rate** setting (slow / medium / fast), changed on
the launcher screen (Android) or in the Mods menu — see
[Options](#options) below; nothing on the pad changes it, and TalkBack's own
rate does not apply because the game never speaks through TalkBack.

The **engine** and the **voice** inside it are the player's. The game starts
`TextToSpeech` with the engine named on the launcher and, after `setLanguage()`,
applies the stored voice by name with `setVoice()`. Naming only the engine was
not enough: `setLanguage()` installs that engine's default voice for the
locale, so an engine choice alone still sounded like stock Google TTS, and a
voice chosen in Android's own settings was never named. An English device keeps
its own locale (US English is the fallback) instead of forcing US English, which
used to replace the chosen voice with the engine default.

A line that describes a **cursor move supersedes the one before it**: menu,
list, bag and battle announcements interrupt, so what is heard is the row under
the cursor rather than a queue of every row passed on the way. Dialogue and
battle text still queue, because a turn's messages belong together and are read
in order.

## Setup screen (ROM and BIOS import)

On Android the game cannot start until the player imports their own cartridge
dump and BIOS, and that happens in the shared engine setup screen — before any
of the layer above exists. The game ships its own subclass of that screen,
`EmeraldSetupActivity`, installed as the launcher by
`android/app/build.gradle`. The layout, size/SHA-1 verification, private-storage
copy, saved-game transfer and immersive mode all stay the engine's code; the
subclass only adds speech.

What it does:

* **Reads the screen on arrival** — the game title, each asset's state
  ("ROM required", "BIOS: verified and ready"), **every other line of text on
  the page** (the card descriptions and the notes under them, including the
  Spoken interface card's own explanation), whether Play is available, and the
  buttons. Skipping the prose left a player who cannot see the card without the
  text that says the spoken settings are there. TalkBack off: through its own
  `TextToSpeech`. TalkBack on: silence from the game, because TalkBack already
  reads the views.
* **Reads every change** — the status lines and button labels are diffed on each
  layout pass, so "Checking ROM…", "Verified and ready", "REPLACE ROM" and
  "Saved game available" are spoken as they appear. A rejected file opens the
  engine's modal error dialog, which is voiced by TalkBack only (see the picker
  note below).
* **Keeps TalkBack informed** — the status TextViews are marked as polite live
  regions, so TalkBack announces verification results and failures it previously
  ignored.
* **Speaks controls as they focus** — arrow keys, Tab, or a gamepad move focus
  through the engine's own focus order and each control is read as it takes
  focus, so setup can be completed without sight and without TalkBack.
* **Is fully TalkBack-navigable** — every control on the screen is a stock
  Android widget, so touch exploration reaches the ROM card, the BIOS card, the
  saved-game card, each CHOOSE/REPLACE button, the **Spoken interface** rows and
  PLAY; each is activated with a double-tap. Status lines carry an asset-qualified
  description ("ROM status: verified and ready") so they are not read bare.
  The engine's "skip this screen on launch" checkbox is hidden: the spoken
  settings live only on this screen, so an option that would skip past them is
  not offered.

Import is still chosen through Android's Storage Access Framework picker. That
picker is a separate system app: game speech cannot reach it. With TalkBack on
it is fully spoken and operable; with TalkBack off the game announces
"File received. Checking it now." when the picker returns. If setup must be
completed with no sight at all and no TalkBack, the supported route remains a
private build that bundles the files (`-PprivateRom=<path>` /
`-PprivateBios=<path>`), which skips this screen entirely. A build that bundles
ROM + BIOS also bypasses the launcher on every start, so its spoken settings and
voice choice cannot be reached there; bundle only for a fixed deployment.

## Playing with a controller

The game is a pad game, so the spoken interface must be reachable from the pad.
Moving the d-pad, stick or touch controls moves the game's own cursor, and every
cursor change, menu, list, battle choice and printed line is spoken as it
happens — no extra navigation layer to learn. Three pad commands cover the rest,
and nothing else is bound by default:

| Input | Spoken command |
| --- | --- |
| **L** | Read the current screen. On a menu, a list or the bag that means **every entry**, not only the highlighted one: "Menu, 6 options: POKéMON, BAG, … Selected: POKéMON, 1 of 6" and the same whole-screen form for lists and bag contents. Battle screens read the field's HP, and with no menu up the text the game last printed is repeated. |
| **Select** | Repeat the last utterance. |
| **Select, then L** | Stop speech immediately. The two presses need not be simultaneous: see below. |
| **Name entry: R instead of Select** | The naming screen reads Select itself (it swaps the keyboard page), so there the modifier moves to R, which that screen ignores: R repeats, R then L stops, L still reads. |

**All seven buttons are options, and each can be mapped to nothing.**
`read-key`, `repeat-key`, `stop-key`, `save-key`, `load-key`, `next-slot-key` and
`state-menu-key` take `L`, `R`, `select`, `start`, `a`, `b` or `none`, edited beside the spoken settings on the launcher or in the Mods
menu and persisted in `mods/state.toml`. They default to the chord above, so a
player who never opens the settings sees exactly the shipped mapping. `none` on
`read-key` switches reading and the stop chord off (stop needs a read press to
complete); `none` on `repeat-key` or `stop-key` switches just that command off.
A Select binding still moves to R on the naming screen, and a custom binding is
left where it was put. An unknown value keeps the default, so a typo cannot
leave a player with no read command. [docs/CONTROLS.md](CONTROLS.md) has the
full table.

Seven commands exist, and all of them are pad buttons: read, repeat and stop
(the shipped chords above), plus save state, load state, next state slot and the
save-state sheet, which are unbound until a player binds them with `save-key`,
`load-key`, `next-slot-key` and `state-menu-key`. Each is one button (`L`, `R`,
Select, Start, A or B, or nothing), so the spoken layer is entirely controller
play - nothing needs a keyboard, the visual Mods menu or TalkBack. Which buttons
to choose, and what a button costs the game, is in
[CONTROLS.md](CONTROLS.md#what-a-button-costs-and-which-ones-to-use). A second
thumb never reaches L on the same frame as Select, so the chords are told apart
by **order** and by a **hold**, never by simultaneity:

* **Select first, then L** — stop. Select alone is held back for about a sixth
  of a second; L inside that window stops speech and the queued repeat is
  dropped, while letting go (or holding Select past it) repeats.

That is the whole chord language. Holding **L and Select together** repeats the
last utterance and does nothing else, however long it is held: there is no
settings screen behind a combination of buttons, so a slow stop or a fumbled
press while playing cannot change how the game talks. A button already held when
the layer starts is not a press.

On a phone the on-screen pad's Select and L buttons send the same keys, so the
commands also work touch-only, and a pad whose L or Select is rebound in the
launcher's button page carries the commands with it (they are read from the
pad's own key state).

A pad direction is read differently in the field and in a menu. In a menu it is a
one-frame tap, which is what moving a cursor wants. In the field it is a
*step*: Emerald only starts walking from a held key, so the same gesture holds
the direction for 16 frames and releases for 8. One press therefore moves
exactly one tile, which is also what a blind player expects from a swipe; hold
the pad down on the controller and the game walks continuously as usual.

Select and L are the two buttons Emerald itself never reads, and a hotkey fires
once per press (holding it does not repeat). One caveat is inherent to the
runtime: the composed `KEYINPUT` is the host's keys AND the synthesized keys, so
a hotkey cannot be masked out of the game. That is why the shipped mapping binds
only Select and L — no direction, A, B, Start or R — since those would also
perform a game action. A player who remaps a command onto a gameplay button
takes that trade deliberately, and can map it back or to `none`.

The spoken interface announces the live mapping briefly when it starts — with
the shipped buttons, "Press L to read the screen, Select to repeat, and Select
then L to stop speech.", or, after a remap, the buttons actually bound, or "The
read command is off." It then says where the settings are — on Android, quit to
the launcher screen; on the desktop build, the Mods menu.

### Settings on the Android launcher

The launcher (the screen that asks for your ROM and BIOS) carries a **Spoken
interface** card with the same options plus the Android voice: read game text
on/off, detail everything or menus-and-battles, speech rate
slow/medium/fast, **Voice engine** and **Voice**.

**Speech rate** changes the launcher's own voice as you tap, so the confirmation
is heard at the new speed — the previous row only rewrote the file, which is
indistinguishable from a setting that does nothing. The game reads the same
value at start-up (0.7 / 1.0 / 1.5; the old 0.8 / 1.3 were too close to normal
to hear the difference on a phone). An older state file that still says
"normal" is read as medium.

**Voice engine** opens the list of installed engines (with "System default"
first and the current choice marked) instead of cycling: a cycle showed one
engine at a time, which reads as "there is only one option". **Voice** opens
the voices that engine reports, each labelled with its locale, quality and
whether it needs a network, with "Engine default" first; choosing one applies
it to the launcher's voice immediately and stores its name for the game. With
TalkBack on, TalkBack reads these lists; with it off, the launcher's own voice
reads the options as a list opens, and the pad's A activates the focused row.

The voice row exists because the system default engine is not necessarily the
one a player chose for their screen reader: TalkBack keeps its own voice
settings, while an app that starts a `TextToSpeech` gets the system default. The
chosen engine is stored in the app's own preferences (an Android package name is
not a game option) and is used by both the launcher's narration and the game's
voice. If the chosen engine has since been uninstalled, speech falls back to the
system default rather than going silent.

The other values are written to the mod state the game reads at start-up
(`mods/state.toml`), so the launcher and the Mods menu edit one setting, and
nothing has to be set twice. **Nothing on the pad changes a setting**: the
chords are read, repeat and stop only, so a combination pressed mid-game cannot
alter how the game talks. To change a setting, quit the game and open the app:
the launcher is shown on every start, so the way back to the settings is always
there. (The engine's own "skip this screen on launch" box is hidden here; an
option that hides the only way back to the spoken settings is worse than no
option.)

The card also refuses to write while the game is running (say, in split screen)
and says to quit first, so a running session cannot overwrite what you just set.

> **Verification status (2026-11-30):** the rate, engine and voice wiring is
> proved on the JVM by `tests/jvm/run.sh` (46 TTS checks and 61 cue-player
> checks), which compiles these classes
> against recording `TextToSpeech`/`Voice` stubs and asserts that slow, medium
> and fast reach `setSpeechRate(0.7/1.0/1.5)`, a chosen voice reaches
> `setVoice` by identity, and a chosen engine's `getVoices()` is the list the
> launcher offers. Preference write/commit failures are reported rather than
> confirmed, and a concurrent stale SoundPool callback cannot mark a replacement
> pool's sample as decoded. The earlier baseline comparison failed 22 of 30
> checks against the previous commit.
> What still needs a device is the sound itself. The voice-engine row, the always-shown
> launcher, whole-screen reading and gamepad confirm on the launcher are
> implemented and **compile-checked** (`javac 17` against the Robolectric
> `android-all` jar, together with the real engine launcher); they have **not**
> been run on a device. The device checklist is in
> [HANDOFF.md](HANDOFF.md#device-checklist-for-the-next-agent-unverified-changes).

### Save states without sight

The runtime's save states are slots 1–9 (files beside the ROM) and its settings
menu has rows for them, which nothing reads aloud. The same slots are reachable
without that menu through a spoken sheet:

* **Tap the top-left corner of the game image.** A tap there is the one tap in
the field with no meaning of its own — it would walk the player into the map's
corner — so nothing is taken away from normal play. The sheet opens only in the
overworld with no menu, list or battle on screen, and opens with the current
slot: "Save state, slot 3. Tap to save, swipe up to load, swipe left or right to
change slot, two-finger tap to close."
* **Tap** saves that slot, **swipe up** loads it, **swipe left/right** changes
the slot ("Slot 4."), and a **two-finger tap**, Back or a long press closes the
sheet. While it is open the frame's touch translation is dropped, so opening,
saving and closing never also walk the player or press a game button.
* Every action ends with its **outcome**, not with an assumption: "Saved to slot
3." once the slot's file has changed (its modification time or size differs
from the instant before the save), "Loaded slot 3." once the runtime's state
epoch has moved (the counter it bumps on every restoration), "Nothing saved in
slot 3." when the slot has no file, and "Slot 3 did not save." / "Slot 3 could
not be loaded." when the engine never delivered.
* The sheet is a **touch** feature: it needs the corner tap, which TalkBack's
  touch exploration would take for itself, so snapshots are for TalkBack-off
  play. The game's own cartridge save works with TalkBack on or off.

The layer does not snapshot anything itself: a game cannot call the runtime's
snapshot code. It delivers the runtime's own edge-triggered slot hotkey (F1–F9
to load, Shift+F1–F9 to save) to the host event queue, which is exactly the
event the desktop function keys and the menu rows produce, and then reads the
slot file back; the path mirrors the engine's rule (`--state-dir/stateN`, else
`<rom>.stateN`, from `--rom` or the game.toml the runtime was started with).
The menu keeps its rows and its behaviour untouched. A session with no host
event queue (a headless run) says save states are unavailable in this session
rather than claiming a save happened.

## Why the game has no accessibility tree

Earlier builds published a virtual tree over the game screen: a status node, the
current choices, the last message and a row of buttons, each activating a
synthesized key press. It read well with TalkBack, and it made the game
**unplayable with a controller**: while that tree exists, TalkBack's navigation
consumes the pad, the keyboard and touch exploration, so the player's inputs move
accessibility focus instead of reaching Pokémon.

The game already speaks everything it draws, so the tree was only ever a second
way to hear the same words — at the cost of the controls. It is gone. The game
screen is marked not important for accessibility (with its descendants), which
keeps TalkBack's navigation away from the emulator, and every line comes from
the game's own `TextToSpeech`.

What that means in play:

* **TalkBack on or off**, the D-pad, A/B, Start/Select, the shoulders and touch
  all reach the game, and the game speaks through its own voice.
* The **setup screen before the game** keeps its normal Android tree, so
  TalkBack reads the ROM/BIOS cards, the Spoken interface card and the Play
  button exactly as it reads any other app.
* The **spoken save-state sheet** is opened by a tap in the top-left corner of
the game image. With TalkBack on, its touch exploration takes that tap, so
  snapshots are a TalkBack-off feature; the game's own cartridge save
  (START → SAVE) works either way.

## What is spoken

| Surface | Speech |
| --- | --- |
| Screen change | "Battle.", "Bag.", "Party.", "PC storage.", "Pokédex.", "Summary.", "Options.", "Shop.", … |
| Start menu / script menus / Yes-No | The option the game drew, plus "3 of 8" when there are more than two |
| Lists (bag, shops, PC boxes) | The item's real name from the list's own item table, plus "4 of 12" |
| Battle, action menu | Fight / Bag / Pokémon / Run with position |
| Battle, move menu | Move name, type and PP of every slot; current slot with position |
| Battle, target menu | Target name and side |
| Dialogue, battle text, banners | The full string the moment the game starts printing it (before the typewriter animation) |
| Battle messages | Same path; a turn's messages are spoken in order |
| Read status (pad L, on-screen L, or `read_status`) | The current screen plus whatever is selected |
| Repeat | The last utterance |
| Name entry (naming screen) | The key under the cursor, the page (upper case / lower case / symbols), row and column on opening and on page changes, the buttons (Change page, Backspace, OK), and the name typed so far as it changes |

Menu labels come from the game itself: the accessibility layer captures the
strings the game prints into the live menu window, in draw order, so it reads
the player's own name in the Start menu and the correct wording of every script
menu without a hardcoded table.

### Name entry

The naming screen is the one screen whose cursor is not an `sMenu` or
`ListMenu`. It is a three-page keyboard: upper case, lower case and symbols,
each four rows of keys plus a button column (Change page, Backspace, OK). The
keys come from the game's own tables in ROM and the cursor's row and column
live in the cursor sprite's data fields, so the layer reads where the cursor is
and what is under it without a table of its own and without writing anything.

Steering is the player's, exactly as for a sighted player: the D-pad moves the
cursor one key at a time, A types the key, and speech follows each move ("m",
"period", "Backspace"). The screen's own keys are named once on entry — Select
swaps the page, B deletes the last letter, Start jumps to OK — because they are
the game's keys and a player who cannot see the keyboard needs to be told them. On opening, and whenever the page changes, it also says
where it is: "Upper case letters. A, row 1 of 4, column 1 of 8." After a key is
typed it says the name so far. Read status (L on a pad, or the on-screen L)
repeats the key, the page and the typed name at any time.

## Exits, nearby things and audio cues

A player who cannot see the screen cannot tell where a door is, so the field
layer watches what is around the player and says it, and marks each event with a
short sound:

| Situation | Speech | Cue |
| --- | --- | --- |
| Door nearby or faced | "Door two steps north. Leads to Mauville City. Walk onto it." | `door` (keeps sounding while in range) |
| Ladder nearby | "Ladder ahead. Walk onto it." | `ladder` |
| Stairs nearby (any floor change the map data marks as stairs) | "Escalator up two steps west. Walk onto it." | `stairs_up` / `stairs_down`, then `stairs_ping` while in range |
| A step on stairs | nothing (the ping alone) | `stairs_ping` |
| Person adjacent | "Boy west. Press A to talk." — the kind comes from the sprite (`Boy`, `Girl`, `Nurse`, `Sailor`, `Bug catcher`, `Old man` …); graphics with no entry still read "Person" | `npc` |
| Trainer adjacent or faced | "Trainer west. Press A to talk." | `trainer` |
| Item ball adjacent | "Item south. Press A to pick it up." | `item` |
| Berry tree or other object adjacent | "Berry tree east. Press A." / "Object east. Press A." | `berry_tree` / `object` |
| Sign, wall clock, TV or other background event faced | "Something to read here. Press A." | `sign` |
| Warp, stairs or a script moved you to another map | "New area. Littleroot Town Brendans House, floor 2." | `map` |
| A press made the game respond | (the game's own text follows) | `ok` |
| A press did nothing | nothing (the cue alone) | `fail` |
| Every completed step | nothing (the cue alone) | `step`, `step_grass`, `step_sand`, `step_water`, `step_ice`, `step_ash` |
| A step the game refused | "Blocked north." (puzzle layer) | `wall` |
| Cracked ice underfoot | nothing (the cue alone) | `ice_crack` |
| Thin ice underfoot | "Thin ice. It may break under you." (read key) | `thin_ice` |
| Waterfall underfoot or faced | "A waterfall. You need Waterfall." / "Waterfall." | `waterfall` |
| A pit or hole underfoot | "Hole underfoot. You will fall through." | `fall` |
| Menu cursor moved | the row (when it is named) | `menu_click` |
| Boulder in the way | "Boulder west. Push east to move it." | `boulder` |
| Floor plate pressed | "Plate underfoot." | `switch` |

**A button press stops the voice.** Every pad press the layer sees - a direction,
A, B, Start, Select, next item - first stops whatever is being said and clears
what was queued, then acts. This layer speaks every line the game prints, so
without that a conversation built a backlog and the player heard it several
presses behind; with it, mashing A through dialogue behaves like reading
quickly. Lines that arrive *without* a press (a door you walked past, a cue's
sentence) still queue, so nothing is cut off by the game merely talking to you.

**Footsteps are the one continuous cue.** The game makes no sound when the
player walks, so before this there was nothing to count tiles by, no way to hear
a corridor end, and no way to notice the ground changing underfoot — the part of
[Pokémon Access](https://github.com/nuive/pokemon-access) whose `s_grass`,
`s_sand`, `s_water` and `s_ice` cues this set follows. The layer requests a cue for each **change of tile**, coloured by the metatile
behaviour the engine uses for movement, and a surfer's step is water whatever
the tile says. Rate limiting can suppress a step, especially during a more
important announcement. Walking on ice,
in sand or in ash therefore sounds different from walking on floor, and a step
that the game refuses adds the `wall` bump on top of the spoken "Blocked
north." — which is how the edge of a room is found by ear.

Footsteps are deliberately the only cues with priority below every
announcement, so a door, a sign or a person is never lost under a step.

**A cue with a side is heard on that side.** Everything in the table that has a
direction — a door, a person, a sign, an item, a wall you just walked into —
arrives panned: to the west it is louder in the left ear, to the east in the
right, and straight ahead or behind it stays centred (two speakers cannot say
"in front", and a confident wrong side is worse than none). This is how
Pokémon Access plays its own movement sounds (`audio.play(path, 0, pan, vol)`
in `gba.lua`), and it means the half-second after a door cue tells you which
way to turn even when the spoken line is buried under the game's music. A cue
with no side of its own — a footstep, a new area — stays centred.

A cue marks something the game itself is silent about. Menus, cursor moves and
the start of a battle already have Emerald's own sounds and music, so the layer
adds nothing there and only speaks.

Turning to face something describes that tile. Nearby exits and adjacent objects
also have directional hints, including when they are not in front of you; there
is no list to page through.

Where the exits come from: the map header's `MapEvents` in ROM lists the warp
events for the current map — each with its tile, its elevation and where it
leads. Tile behavior distinguishes doors, ladders, escalators and directional
exits; elevation alone does not identify a staircase or its direction.
Destination names include floor numbers when the map metadata supplies them.
Other warp tiles are described neutrally as exits rather than guessed stairs.
Dynamic warps with a recognizable warp tile are included without inventing a
destination; inert placeholder records are ignored.

Two rules keep the exits usable:

* A warp whose destination is the ROM's `127/127` filler is ignored; several
  interior maps (the moving truck included) carry those.
* Doors and stairs are told apart by the metatile behavior and by the floor
  token in the destination's map name (`1F`, `B1F`), not by elevation.
  Elevation is the tile's required elevation: a cave ladder at the same
  elevation as the floor is still stairs, and a door beside a stair is still a
  door. A door-like tile onto a different floor (the department-store
  escalator) is stairs. When the data does not say which way, the line is
  "Stairs ahead."

A door is spoken when it comes within two tiles. The sentence does not repeat
while you stand there; the sound does, about every half second. Only one
landmark pulses at a time — the cues take turns, so a door, the person beside it
and the sign in front do not all chime at once — and that pulse continues for
stairs, a person, a sign, an item or an object while that thing is still what
you are next to.

Signs, the wall clock, the TV and the rest of the furniture are not objects: the
map lists them in a separate `bgEvents` table (`struct BgEvent`: tile,
elevation, a facing kind and the script that runs on A). They have no sprite, so
before this they were the one silence left — turning to the clock said nothing.
The look probe now walks that table with the same rules as the engine's
`GetBackgroundEventAtPosition`: the tile you face, your elevation (or a record
that accepts any elevation), and the authored side from
`BG_EVENT_PLAYER_FACING_*`, so a sign that is only readable from the south says
nothing when you face it from the north. An elevation of **0** is the game's
`ELEVATION_TRANSITION` and is accepted at any elevation, exactly as
`GetBackgroundEventAtPosition` does; **3** is `ELEVATION_DEFAULT`, the ordinary
ground elevation, so it matches only a player standing at 3. (Reading those two
the other way round made every sign authored at 0 — the usual value for a town
sign — silent as soon as the player's elevation differed.) Hidden-item and
secret-base records
are skipped: naming them would hand the player something the game means them to
find. The wording stays neutral ("Something to read here") because the table
carries a script pointer, not a name; pressing A then reads the game's own text
for that clock or sign.

The sentence does not repeat on a timer. A thing is described when it becomes
what you are facing or what you have just walked up to, and standing still
afterwards does not narrate it again. The sound keeps pulsing while a door,
stairs, a person, a sign, an item or an object is still in range, so the
landmark stays findable after the sentence has finished. The spoken line and
the sound are separate switches — see [a11y-sfx.md](a11y-sfx.md) for the asset
provenance, the CC0 license and how to add a cue.

## Puzzles, gyms and maze rooms

The read command (L) adds a puzzle line only in a room that has a puzzle, from
the game's own data and read-only: the metatile behaviour underfoot and in front
(ice, cracked floors, rails, ledges, warp panels, pits, deep water), the map
header's coord events (gym plates, Trick House tiles), the live map grid diffed
when a script rewrites the room with `setmetatile` (a switch, a turnstile, a
door opening), and the Trick House's own gate and arrow tables.

A **coord-event tile is a plate only indoors** (`MAP_TYPE_INDOOR`). Outdoors a
coord event is the script that plays a scene when you walk over it, so an
ordinary route, town or cutscene tile says nothing about it. Before this pass the
read key trusted the count alone, so every route trigger was read out as
"Puzzle. Plate five steps north." — the puzzle announcing itself where there was
no puzzle.

In a gym the line is the room's facts: "Puzzle. Plate two steps north. Open north
and east. Blocked west." A plate underfoot answers "Plate underfoot."; a press
that swaps the room answers "Paths swapped north-east." Special ground without a
switchboard names the ground instead — "Ice. 5 steps, next staircase at 8.",
"Floor. On foot." — and a warp, a fall or an ice slide that moves you without
input says "You were moved three tiles west."

Nothing repeats on a timer: a line is spoken when the fact changes, and ordinary
floor, ordinary objects and ordinary walking stay silent.

## Options

The options are set **before you play**, not from the pad. On Android the setup
screen carries them in a **Spoken interface** card (including the voice-engine
row, which opens a list of engines rather than cycling): each option cycles its
value when you tap it and saves as it does. On desktop they are in the Mods menu
(Mods → Accessibility → Spoken Interface). No button combination changes a
setting while the game is running, so a fumbled press mid-battle cannot alter
how the game talks, and nothing has to be remembered as a chord.

| Setting | Values | Meaning |
| --- | --- | --- |
| Read game text | on / off | Speak printed dialogue and battle text as it appears. Off keeps screens, menus, lists and battle choices. |
| Detail | Everything / Menus and battles only | "Everything" reads all printed text, including banners and summaries. |
| Speech rate | Slow / Normal / Fast | Android TTS rate of the game's own voice. |
| Voice engine (Android) | System default / any installed engine | Which text-to-speech engine speaks. The system default is not necessarily the engine a screen reader uses. The voice *within* that engine is the one chosen in Android's text-to-speech settings. |
| Read screen button | L / R / Select / Start / A / B / None | The button that reads the current screen. |
| Repeat button | same list | Repeats the last thing said. On the naming screen a Select binding moves to R, because that screen uses Select. |
| Stop button | same list | Pressed with the read button, silences speech immediately. |
| Save state button | same list | Saves a spoken save state. Off by default. |
| Load state button | same list | Loads the current save state. Off by default. |
| Next slot button | same list | Steps to the next save-state slot. Off by default. |
| State menu button | same list | Opens the spoken save-state sheet. Off by default. |

The card lists **every** option the manifest declares, including turning a pad
command off. That is a rule, not a courtesy: an installed APK's files are not
something a player can open, so an option that exists only in the manifest or
only in documentation does not exist at all. Each of these rows opens a list of
buttons (a cycle shows one value at a time and reads as "there is only one
option"), and with TalkBack off the launcher's voice reads the choices.

These are the **same stored options** the Mods menu (Mods → Accessibility →
Spoken Interface) shows, kept in the mod's own state file
(`mods/state.toml`). The launcher writes that file directly and the game reads
it at start-up, so the launcher and the menu are one setting: change it in
either place and both agree, and it survives a restart. The **Voice engine** row
is the exception: it is an Android fact, stored in the app's preferences rather
than the mod state, and only the launcher offers it.

The feature ships **enabled** for fresh profiles so a player who cannot see the
Mods menu still gets speech. Turning it off stops all speech until it is turned
back on.

## How it works

* **Scene classification** is shared with the touch policy
  (`src/touch/emerald_scene.cpp`): game callbacks, `sMenu`, ListMenu tasks,
  battle controller function pointers and text printers, all read-only.
* **Text capture** hooks `AddTextPrinter` (`0x0800467C`) at entry. Field
  messages and battle messages build a `TextPrinterTemplate` on the stack and go
  straight to that function, so it is the only entry point that sees *all* game
  text — `AddTextPrinterParameterized` does not see either. The hook decodes the
  string from guest memory at call time, before the buffer can be reused.
* **List names** are read from the ListMenu template that lives in the task's
  data area (`items` pointer at task `+0x08`, 8-byte
  `{ const u8 *name; s32 id; }` entries).
* **Input** is synthesized only: `KeySynth` taps, the same mechanism the touch
  policy and the D-pad use. Nothing writes guest memory, VRAM, palettes, saves
  or ROM, and no guest function is called.
* **Threads**: the accessibility UI (Android) queues commands into a small
  mutex-protected buffer; the emulation frame drains it, so no Java callback
  ever touches game state directly.

### Files

| File | Role |
| --- | --- |
| `src/accessibility/emerald_a11y.h` | Interface: frame hook, actions, speech sink |
| `src/accessibility/emerald_a11y.cpp` | State watching, text capture, speech content, navigation |
| `src/accessibility/emerald_a11y_android.cpp` | JNI bridge to `TextToSpeech`, the activity and the cue player |
| `src/accessibility/emerald_nav.cpp` | Exits, stairs, what the player faces, nearby people/items/objects, map transitions |
| `docs/PLAYTEST.md` | What has been checked against the ROM, and where automated play stops |
| `src/accessibility/emerald_cues.cpp` | Event → cue mapping, cooldowns, priorities |
| `docs/a11y-sfx.md` | Cue assets: sources, licenses, hashes, fallbacks |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/A11yCues.java` | `SoundPool` playback and synthesized fallbacks |
| `src/mods/emerald_accessibility_plugin.cpp` | Mod activation and options |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/EmeraldAccessibility.java` | The game's own TTS, and hiding the game screen from accessibility services |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/EmeraldSetupActivity.java` | Spoken launcher: setup screen narration, live regions, focus speech, gamepad confirm, Spoken interface card |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/SetupVoice.java` | TTS/announcement helper for the setup screen (chosen engine, restart on change) |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/VoiceSettings.java` | Which installed TTS engine speaks: stored choice and the list the launcher cycles |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/SpokenUiSettings.java` | The \"Spoken interface\" card's editor for the mod's `state.toml` options |
| `android/app/build.gradle` | Derives the app manifest from the engine's, rewriting only the launcher activity |
| `mods/preloaded/packages/pokemon-emerald.accessibility.spoken-ui/` | The catalog entry |

The Java sources are added to the app module by `android/app/build.gradle`; the
engine's shell is untouched.

## Testing

Desktop builds speak to stderr (`[emerald:a11y] speak: …`), which makes the
content testable without a device. The TCP debug port (19892) exposes the layer:

```
{"cmd":"emerald_a11y_status"}                  scene, status, items, selection
{"cmd":"emerald_a11y_log"}                     the recent utterances, with frames
{"cmd":"emerald_a11y_action","action":"down"}  drive input: up/down/left/right/
                                               confirm/cancel/start/read_status/
                                               repeat/stop/select/next/prev
{"cmd":"emerald_a11y_speak","text":"test"}     inject an utterance
{"cmd":"emerald_a11y_nav"}                     map, position, facing, the tile being
                                               looked at, warps, nearest exit,
                                               adjacent person/item/object
{"cmd":"emerald_a11y_cues"}                    the cue table (name, asset, cooldown,
                                               priority, description)
{"cmd":"emerald_a11y_cue","name":"door"}      play one cue on demand
{"cmd":"emerald_a11y_target","x":9,"y":9}   announce "You have arrived." on that tile
{"cmd":"emerald_a11y_target","clear":1}      drop the target
```

Cues are logged as `[emerald:a11y] cue: <name> (<asset>)` and cue-plus-speech
lines read `cue: npc (npc) + speak: Person south. Press A to talk.`, so the whole
mapping can be checked headlessly.

A useful check is a scripted route (the existing touch scenarios) with the log
pulled afterwards: every scene the route enters should produce one screen
announcement, every menu open one item announcement, and every dialogue line
exactly one utterance. The Java layer needs a device: confirm that the game
speaks through its own `TextToSpeech`, and that with TalkBack running the pad,
buttons and touch still reach the game instead of moving accessibility focus.

## Limits

* The **desktop** pre-boot launcher (the engine's Dear ImGui recomp-ui screen)
  is not covered; it belongs to the engine, not the game. On Android the ROM and
  BIOS setup screen does speak (see above).
* Android's Storage Access Framework file picker is a system app and cannot be
  voiced by the game; use TalkBack for it, or a build with bundled files.
* Screens are announced by name; contents are read when the game prints them or
  when a menu/list is open. The naming screen's keyboard is read (above); other
  free-form screens without an sMenu/ListMenu, such as the PokéNav map cursor,
  have no item labels yet and speak only their printed text.
* The overworld is announced as "Overworld"; area names arrive through the
  game's own map-name banner, which is spoken as text.
* Link battles and records replay through the same battle windows; they are
  spoken like any battle.
* The game screen is hidden from accessibility services on purpose (see *Why
  the game has no accessibility tree*). A player who relies on TalkBack to
  operate apps gets the game's spoken interface instead, and its touch sheet
  needs TalkBack off.

## Verified against the game (headless session)

`artifacts/playtest/run_session_v2.py` drives the real binary and records what
reaches the speech sink; see `docs/PLAYTEST.md` for the beats. The run covers
the whole spoken path: boot, title, intro, name entry, the truck, Littleroot,
Route 101, the rescue, the starter battle, a wild encounter, the battle Bag, a
Poké Ball throw, a catch, the Pokédex registration and the nickname keyboard.
Fixes that session produced:

* text is captured at `AddTextPrinter` (`0x0800467C`) again: the generated
  corpus now carries the hook's entry check, so battle narration ("Wild
  ZIGZAGOON appeared!", "TORCHIC used SCRATCH!", "fainted", EXP), script
  message boxes and menu labels speak with the exact string the game prints;
* the `gStringVar4` poll is a fallback for a corpus without that check only, so
  a field box's text is no longer repeated after every battle message;
* one printer call can carry several lines; each printed line is its own label,
  so prompts say "YES."/"NO." and "BOY."/"GIRL." instead of "Option 1 of 2";
* a pad direction in the field holds long enough for the turn *and* the walk,
  so one press is one tile even when the step starts by turning;
* the opening truck's moving box is announced as a box, not a person;
* the title screen / main menu line is announced once, not twice;
* printed text is read in full (the game's message buffers are 1000 bytes), so
  the intro's longest page no longer stops mid-sentence;
* the naming screen's keyboard rows are not read as dialogue; its own reader
  speaks the key under the cursor, the typed name and OK.
