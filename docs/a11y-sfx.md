# Accessibility audio cues: assets and mapping

The spoken interface plays short sound cues for events that matter when you
cannot see the screen. The cues come from the accessibility layer only: they are
mixed outside the emulated console, so Emerald's own music, sound effects and
menus are untouched.

* Event detection lives in `src/accessibility/emerald_nav.cpp` (what is nearby:
  warps, stairs, people, items, map changes).
* The event → sound mapping and the anti-repetition rules live in
  `src/accessibility/emerald_cues.cpp` (`kCueTable`).
* Turning a sound name into audio lives in the app:
  `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/A11yCues.java`.
* The files themselves are in `android/app/src/main/assets/a11y/sfx/`.

Because detection, mapping and playback are three separate pieces, adding a cue
is a table row plus an asset — no change to the game, the menus or the
navigation code.

## Mapping

| Cue | Event | Asset | Spoken alongside (optional) |
| --- | --- | --- | --- |
| `door` | A door or exit warp is within two tiles, or the player faces one | `door.wav` | "Door here. Press A to exit." / "Door two steps north. Press A to exit." |
| `stairs_up` | Stairs that lead up are near | `stairs_up.wav` | "Stairs up … Walk onto them." |
| `stairs_down` | Stairs that lead down are near | `stairs_down.wav` | "Stairs down … Walk onto them." |
| `map_transition` | The map changed (door, stairs, script warp) | `map.ogg` | "New area." plus the area's own speech |
| `npc` | A person is adjacent | `npc.ogg` | "Person west. Press A to talk." |
| `object` | An interactive object is adjacent | `object.ogg` | "Object east. Press A." |
| `sign` | A sign, the wall clock or the TV is in front of the player | `sign.ogg` | "Something to read here. Press A." |
| `trainer` | A trainer (not an ordinary person) is near | `trainer.ogg` | "Trainer west. Press A to talk." |
| `item` | A collectible item ball is adjacent | `item.ogg` | "Item south. Press A to pick it up." |
| `target` | A navigation target is reached | `target.ogg` | "You have arrived." |
| `ok` | A press produced a response (dialogue, menu, warp) | `ok.ogg` | (the game's own text) |
| `fail` | A press produced nothing | `fail.ogg` | — |
| `step` | A completed step on ordinary ground | `step.wav` | — |
| `step_grass` | A step in tall, long or short grass | `step_grass.wav` | — |
| `step_sand` | A step on sand or deep sand | `step_sand.wav` | — |
| `step_water` | A step while surfing | `step_water.wav` | — |
| `step_ice` | A step on plain ice (`MB_ICE`) | `step_ice.wav` | — |
| `step_ash` | A step in deep ash | `step_ash.wav` | — |
| `wall` | A step the game refused (wall, closed door, fence) | `wall.wav` | "Blocked north." from the puzzle layer |
| `ice_crack` | Stepped onto cracked ice (`MB_CRACKED_ICE`): it already broke once | `ice_crack.wav` | — |
| `thin_ice` | Thin ice underfoot (`MB_THIN_ICE`): it may break now | `thin_ice.wav` | — |
| `waterfall` | A waterfall underfoot or in front | `waterfall.wav` | — |
| `fall` | A pit or hole underfoot, the square where the next step drops you | `fall.wav` | "Hole underfoot. You will fall through." |
| `menu_click` | The menu or list cursor moved to another row | `menu_click.wav` | (the row, when it is named) |
| `boulder` | A pushable boulder is the thing in the way | `boulder.wav` | "Boulder west. Push east to move it." |
| `switch` | A floor plate answered the press | `switch.wav` | "Plate underfoot." |

### Footsteps

Walking is the only thing the player does constantly and the game makes no
sound for it at all: a step is silent, so there is nothing to count tiles by,
no way to hear a corridor end, and no way to notice that the ground underfoot
changed. This is the part of [nuive/pokemon-access](https://github.com/nuive/pokemon-access)
(its `s_grass` / `s_sand` / `s_water` / `s_ice` cue set) that was still missing
here, and it is what makes "am I still moving?" answerable at all.

* One cue per **change of tile**, never per frame: an ice slide or a forced move
  is announced as speech elsewhere, and a cue per frame would machine-gun
  everything else.
* The surface comes from the metatile behaviour byte the engine itself uses for
  movement (`step_surface_of_behavior` in `emerald_terrain.h`), and a surfer's
  step is water whatever the tile says (`gPlayerAvatar.flags` bit 3).
* Footsteps are **priority 0 with a 6-frame cooldown**, unlike every other cue:
  rate-limiting them like announcements would silence exactly the moments the
  player is walking quickly. That also means any other cue wins the 12-frame
  global gap, so a door or a sign is never lost under a step.
* A refused step — pressing into a wall, a closed door or a fence — sounds
  `wall` as well as speaking "Blocked north.". The bump is how the edge of a
  room is found by ear rather than only being told once.

**Only events Emerald is silent about get a cue.** Menus and their cursor moves,
list scrolling, and the start of a battle all have the game's own effects and
music already, so nothing is layered on top of them — a second sound there would
only fight the one the player is already hearing. A sign, the wall clock, a TV or
a trainer standing in front of you makes no sound at all, which is exactly what
these cues are for.

Speech and cues are independent switches: with "Read game text" off you still
get the cues; with cue play disabled you still get the announcements.

## Stereo position (pan)

A cue that belongs to something with a side is played on that side. The native
layer passes a pan with the cue: `play_cue(cue, say, pan)`, where `pan` is
thousandths from -1000 (hard left) to +1000 (hard right), clamped in
`emerald_cues.cpp`. The direction comes from where the thing is: a door to the
west is -650, a person to the east is +650, straight ahead is 0.

That value travels as `CueFn(asset, say, interrupt, pan)` → the JNI call
`A11yCues.play(String, int)` → `SoundPool.play(id, left, right, …)`, where the
far channel is damped to `1 - |pan|/1000` and the near one stays at 1.0, so a
centred cue sounds exactly as it did before panning existed. A cue waiting on
the decoder keeps its pan (`sPanById`), and the synthesized fallback tone is
centred because `ToneGenerator` has no position.

This mirrors Pokémon Access, which pans its movement and wall sounds by
direction (`audio.play(scriptpath .. "sounds\\common\\s_wall.wav", 0, pan, vol)`
in `gba.lua`) — the piece of that project worth taking, since it conveys a side
without a sentence.

## Sound-by-sound against Pokémon Access

Their GBA script plays twelve sounds. Every one of them now has a home here,
except the two that would duplicate something we say instead:

| Theirs | Ours | Status |
| --- | --- | --- |
| `s_default`, `s_grass`, `s_water` | `step`, `step_grass`, `step_water` | imported |
| `s_ice`, `s_thin_ice`, `s_cracked_ice` | `step_ice`, `thin_ice`, `ice_crack` | imported |
| `s_wall` | `wall` | imported |
| `s_door` | `door` | imported |
| `s_rotating_door` | — | the Trick House gate speaks its state already; a cue is the next step |
| `s_boulder` | `boulder` | imported (new) |
| `s_hole` | `fall` | imported |
| `s_waterfall` | `waterfall` | imported |
| `pass` / `no_pass` | — | both would duplicate `step` and `wall` |
| `indicator` | `menu_click` | imported (new) |
| `s_switch` | `switch` | imported (new) |
| `s_mad` | — | their "ledge in the way" sound; the ledge line is spoken here |

Their `s_stairup` / `s_stairdown` are also imported (`stairs_up`,
`stairs_down`). The `gb/` folder (`menusel`, `s_cut`, `s_rod`, `s_fly`,
`s_whirl`) belongs to the Game Boy games and has no GBA trigger.

## Every sound also speaks

A cue is never a sound on its own. `play_cue(cue, say, pan)` plays the asset and
speaks a sentence in the same call: the caller's own line when it has one ("Door
two steps north."), and otherwise the cue's default sentence from
`kDefaultSay` ("Door.", "Thin ice. It may break.", "You fell.", "A switch
answers."). A caller that has already spoken passes `""`, which plays the sound
without saying the same fact twice — the pit line uses that because falling into
the same hole twice is two events and the default path de-duplicates repeats.

Three classes stay deliberately silent, and the test pins them: footsteps (one
sentence per tile would talk over everything), the menu click (the row's own
label is the speech), and the A-press results (the game's printed text is).

## Level and stream budget

The imported cues are game-audio captures, not designed earcons, so two things
had to be fixed before they could be heard over Emerald's own music:

* **Loudness.** The captures arrived at whatever gain the recording had —
  `door.wav` peaked at −6 dBFS, `wall.wav` and `switch.wav` the same, while
  `menu_click.wav` peaked at 0 — so the door was half the loudness of a cursor
  click. `tools/normalize_a11y_sfx.py` trims the silence off each WAV, caps its
  length, fades the cut, and peak-normalises every cue to **−1.5 dBFS**.
* **Stream budget.** The step cue fires every 100 ms (a 6-frame cooldown), and
  `step_grass.wav` was 0.86 s long: footsteps alone needed nine `SoundPool`
  streams while the pool had six, so every door, stairs and wall cue had its
  stream stolen by the next footstep about 100 ms in. That is heard as "the door
  sound is gone" and "all the cues are quiet". Footsteps are trimmed to 0.20 s
  (shorter than the gap between steps) and the pool holds 24 streams, so no cue
  that can legitimately overlap another is cut off.

Run `python3 tools/normalize_a11y_sfx.py --check` to see what a re-import would
change; it exits 1 when anything would.

## Anti-repetition

* Each cue has its own cooldown in `kCueTable` (in frames, 60 fps), so a door
  does not retrigger while you stand next to it. The cooldown is per cue class,
  not per event, so it must stay short: a row of houses, a Centre beside a Mart
  or walking straight back out of a gatehouse meets several doors inside the old
  180-frame (3-second) window, and every door after the first was silent. Doors
  and stairs are 30 frames now, and a door outranks `map_transition` so facing
  the exit of the room you just entered still sounds.
* A global gap of 12 frames separates any two cues, and higher-priority cues
  (`door` at 5, then `map_transition`, `interact_ok`, `interact_fail`) win over
  ambience.
* A nearby person/item/object is announced again only when it changes (different
  tile or different kind). Nothing repeats on a timer, so standing still is
  silent.
* A new cue is at least 12 frames (200 ms) after the last one and the longest
  asset is 0.5 s (`map.ogg`), so at most four are sounding at once. The player
  builds its `SoundPool` with six streams: with two, the platform stopped the
  oldest stream to make room and cut a cue off mid-sound (heard as a choppy,
  half-length cue).
* Cue samples use `AudioAttributes.USAGE_GAME`, which Android routes to
  `STREAM_MUSIC` - the stream SDL plays Emerald's own audio on - so the cues
  follow the same volume control as the game. The sonification usage used
  before maps to `STREAM_SYSTEM`, which silent mode mutes on its own, leaving
  the game audible with no cues at all. The fallback `ToneGenerator` uses
  `STREAM_MUSIC` too.

## Assets

There are three kinds of file here. Two are original to this project and carry no
restriction (CC0); the third set is imported from Pokémon Access, and its
provenance is stated exactly in its own section rather than folded into the
CC0 claim.

### Generated for this project (sign, trainer)

Two cues were synthesized for this layer rather than licensed: no third-party
sample is involved, they are original arithmetic waveforms, and they are
dedicated to the public domain under **CC0 1.0**. The generator is committed at
`tools/make_a11y_cues.py` (deterministic; needs `numpy` and `soundfile` only to
regenerate), so anyone can rebuild or retune them and check that the files match:

    python3 tools/make_a11y_cues.py

| File | Shape | SHA-1 | Bytes |
| --- | --- | --- | --- |
| `sign.ogg` | paper rustle under a soft two-note chime (C6, G6) | `d8a56352bb9a625b4d3d0b5f58488673b07d91d4` | 5182 |
| `trainer.ogg` | two firm descending blips (G5, C5) | `7a10a593ad802c0430e53bf30691e49729457003` | 4371 |

### Generated for this project (surfaces Pokémon Access has no sound for)

Two surfaces still have no imported sound, so they stay synthesized: sand and
deep ash. They come from the same generator as the wall it replaced,
`tools/make_a11y_cues_stdlib.py`, which uses **only the Python standard
library** (`wave`, `math`, `random`). The sign/trainer generator above needs
numpy and libsndfile, which are not available in every build environment, and
these cues have to be regenerable by anyone checking the repository. They are
original arithmetic waveforms with no third-party sample, dedicated to the
public domain under **CC0 1.0**. Output is 22.05 kHz mono 16-bit WAV, which
`SoundPool` decodes exactly like the Ogg files next to them.

    python3 tools/make_a11y_cues_stdlib.py

| File | Shape | SHA-1 | Bytes |
| --- | --- | --- | --- |
| `step_sand.wav` | a longer, lower crunch, 100 ms | `c24320257cc14410699243b2ed61bba5eb495864` | 4454 |
| `step_ash.wav` | a muffled thump, darker than sand, 80 ms | `845cbf3bd872a87714a0fc0f7f48f3b054effb6c` | 3572 |

The generator still builds all seven; the five that were replaced by imported
sounds are simply overwritten by the import (see below).

### Imported from Pokémon Access

These twelve files come from
[nuive/pokemon-access](https://github.com/nuive/pokemon-access), `sounds/gba`
and `sounds/common`. They are the clearest cue set anyone has made for these
games, and the player asked for them by name after hearing the synthesised set.
`tools/import_pokemon_access_sfx.py` fetches them and rewrites 8-bit sources as
signed 16-bit PCM (Android's WAV decoder is dependable for 16-bit and not for
unsigned 8-bit); sample rate and channel count are untouched.

Provenance, stated plainly: the `gba/` files are captures of the game's own
sound effects (44.1 kHz stereo, 0.5–0.9 s), and the upstream repository carries
**no licence**. They are the game's audio, not that author's original work, so
they are not CC0 and this project's CC0 dedication does not extend to them.
Whether redistributing them is acceptable is the repository owner's decision,
and it was made deliberately. The `common/` files are the older
pokecrystal-access tone set.

| File | Upstream | SHA-1 | Bytes |
| --- | --- | --- | --- |
| `door.wav` | `gba/s_door.wav` | `2884f2ef64e433698f30f8f8c729430da1a0e448` | 117644 |
| `stairs_up.wav` | `common/s_stairup.wav` | `3b6a5c160aa0be81b928d09b411b016d99af70ad` | 55168 |
| `stairs_down.wav` | `common/s_stairdown.wav` | `2b45a131531ead0ca4db767bc675fe9dc634b8eb` | 55168 |
| `step.wav` | `gba/s_default.wav` | `5f49d7523871aeba379add2558500c53b4fa551a` | 93584 |
| `step_grass.wav` | `gba/s_grass.wav` | `8ea135ed1dbd3c8d742a4eddae16b26702fdd8f4` | 152044 |
| `step_water.wav` | `common/s_water.wav` | `b2dab54eb51d5b6593b10d7ea3679d2e15aa022d` | 22272 |
| `step_ice.wav` | `common/s_ice.wav` | `69638a364e643271b6cbb60818b90a232a253104` | 14708 |
| `wall.wav` | `common/s_wall.wav` | `9b22c838e9bb27b87c3927e715f3db491b097b26` | 19772 |
| `ice_crack.wav` | `gba/s_cracked_ice.wav` | `eb6a261a5e3674cf257588ac9a85428cc68c28f4` | 152044 |
| `thin_ice.wav` | `gba/s_thin_ice.wav` | `368122a1a60c3256d20fe651d82b132f963438f6` | 152044 |
| `waterfall.wav` | `common/s_waterfall.wav` | `66d0f101adca519cd71762b223f2f42a9a6cb682` | 22266 |
| `fall.wav` | `common/s_hole.wav` | `b0047324fbdcc95374929cee4fb6d5ffe46af672` | 19888 |
| `menu_click.wav` | `gba/indicator.wav` | `d4e281697db563ce5a248dc36764e3a44a8600e3` | 58844 |
| `boulder.wav` | `gba/s_boulder.wav` | `e4923c1786582f4923ad02bda5ce5b1d42c70ea7` | 72044 |
| `switch.wav` | `common/s_switch.wav` | `e78461543f9976ec1d5f7e2bbfb819d8a5ac11ca` | 12512 |

The player prefers `.ogg` over `.wav`, so the old `door.ogg`, `stairs_up.ogg`
and `stairs_down.ogg` were deleted when the imports landed; otherwise the
Kenney files would have kept winning and the import would have been inaudible.

### Kenney Interface Sounds (the original ten)

All ten files come from one pack, **Kenney · Interface Sounds 1.0**
(<https://kenney.nl/assets/interface-sounds>), released under **CC0 1.0
Universal** (<https://creativecommons.org/publicdomain/zero/1.0/>). CC0 places
the work in the public domain: no attribution is required, and none of the
files carry a share-alike or notice requirement. The pack's own `License.txt`
is kept next to the assets as
`android/app/src/main/assets/a11y/sfx/LICENSE-kenney-interface-sounds.txt`.

Kenney asks (optionally) to be credited; this document and the app's about text
credit "Kenney (kenney.nl)" as a courtesy.

| File | Original in pack | SHA-1 | Bytes |
| --- | --- | --- | --- |
| `door.ogg` | `open_001.ogg` | `3a6618eb9346042410a3081404d4696593539b5e` | 9834 |
| `stairs_up.ogg` | `maximize_001.ogg` | `0b4b11b40ad04369fe6bb8fc4838c3e87f024a49` | 12111 |
| `stairs_down.ogg` | `minimize_001.ogg` | `fff6d3e123067ecd6980b44430c9af7a26cd073c` | 11924 |
| `map.ogg` | `switch_003.ogg` | `0a7fc8581201c09034c315d0898154b3e7e3e96f` | 9653 |
| `npc.ogg` | `question_001.ogg` | `fcf5f69154431e52fc6a2250c3f40a6678853d89` | 11700 |
| `object.ogg` | `click_002.ogg` | `7bc0eb2c71afe88c77d066b35a0bc75c5ef80fd4` | 4275 |
| `item.ogg` | `pluck_001.ogg` | `c658b24e88542f4cb04029cd3fef0bda8959ecc7` | 6317 |
| `target.ogg` | `tick_001.ogg` | `4a02fc8e21a4db678c3f082f4ea8c4904bcde72c` | 4497 |
| `ok.ogg` | `confirmation_001.ogg` | `778f174aeb2eb8c2e456bfdb9ab5b50bb766a911` | 8968 |
| `fail.ogg` | `error_001.ogg` | `82b764e3bcaf2c0ae3b4d17e469f662e94aa9818` | 7373 |

The originals are 44.1 kHz mono Ogg Vorbis, between half a second and a second
and a half long, and are copied unmodified — only the names change. The four
generated files are the same format, 0.26–0.30 s long. Whole directory: 128 KB.

## Where the cues are played (audio stream)

`A11yCues` builds its `SoundPool` with **`USAGE_GAME`** and its fallback
`ToneGenerator` on **`STREAM_MUSIC`**, so a cue shares the media stream with the
game's own audio: it is audible whenever the game is, at the same volume, and it
ducks nothing. Two earlier placements failed in ways worth not repeating:
`USAGE_ASSISTANCE_ACCESSIBILITY` is treated as speech and ducks the game for the
duration of every cue, and `USAGE_ASSISTANCE_SONIFICATION` routes to the system
stream, which a phone can mute while media keeps playing — the game was heard
perfectly and every cue was silent.

The player looks for `<asset>.ogg` and then `<asset>.wav`: the ten original cues
are Ogg Vorbis and the footsteps are the generated WAVs above.

## No asset? Synthesized fallback

`A11yCues` asks `SoundPool` for `a11y/sfx/<name>.ogg`. If the file is missing
(unpackaged build, trimmed APK) or the platform refuses the stream, it falls
back to a `ToneGenerator` tone chosen per event class, so a packaging mistake
degrades a cue instead of silencing it:

| Cue | Tone |
| --- | --- |
| `ok`, `target` | `TONE_PROP_ACK` |
| `fail` | `TONE_PROP_NACK` |
| `item` | `TONE_PROP_BEEP2` |
| `door`, `map` | `TONE_PROP_PROMPT` |
| `stairs_up` / `stairs_down` | `TONE_DTMF_9` / `TONE_DTMF_6` |
| `npc`, `object`, `sign` | `TONE_PROP_BEEP` |
| `trainer` | `TONE_PROP_ACK` |
| `step`, `step_grass`, `step_sand`, `step_water`, `step_ice`, `step_ash` | `TONE_DTMF_1`, `_2`, `_3`, `_4`, `_5`, `_7` |
| `wall` | `TONE_PROP_NACK` |

Missing assets are logged once per name (`no asset for cue '…'`) and the tone
takes over from then on.

## Adding a cue

1. Add a row to `kCueTable` in `src/accessibility/emerald_cues.cpp`: name,
   asset name, cooldown in frames, priority, description.
2. Drop the audio in `android/app/src/main/assets/a11y/sfx/<asset>.ogg` — or add
   the cue to `tools/make_a11y_cues.py` and generate it, which keeps the
   provenance trivially clean.
3. Record its source, author, license, link and SHA-1 in the tables above.
4. Give it a fallback tone in `A11yCues.java` so a missing asset stays audible.
5. Call `play_cue(Cue::YourName)` from whichever detector sees the event.

Nothing else changes: the desktop/headless build logs
`[emerald:a11y] cue: <name> (<asset>)` for every cue, so the mapping is testable
without a device.
