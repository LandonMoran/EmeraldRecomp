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
| `door` | A door or exit warp is within two tiles, or the player faces one | `door.wav` | "Door ahead. Leads to Mauville City. Walk onto it." / "Door two steps north. Leads to … Walk onto it." |
| `stairs_up` | A floor change upward is near (spoken once) | `stairs_up.wav` | "Escalator up ahead. Walk onto it." |
| `stairs_down` | A floor change downward is near (spoken once) | `stairs_down.wav` | "Escalator down ahead. Walk onto it." |
| `ladder` | A ladder is near | `ladder.wav` | "Ladder ahead. Walk onto it." |
| `berry_tree` | A berry tree is adjacent | `berry_tree.wav` | "Berry tree east. Press A." |
| `step_stairs` | A step on stairs, and the ping while stairs are in range | `stairs_ping.wav` | "Stairs ahead. Walk onto them." when the data gives no direction |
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

* One cue is requested per **change of tile**, never per frame: an ice slide or a forced move
  is announced as speech elsewhere, and a cue per frame would machine-gun
  everything else. The rate limiter may suppress a request.
* The surface comes from the metatile behaviour byte the engine itself uses for
  movement (`step_surface_of_behavior` in `emerald_terrain.h`), and a surfer's
  step is water whatever the tile says (`gPlayerAvatar.flags` bit 3).
* Footsteps are **priority 0 with a 6-frame cooldown**, unlike every other cue:
  rate-limiting them like announcements would silence exactly the moments the
  player is walking quickly. They ignore the 12-frame global gap, so a door
  line or a landmark beacon cannot swallow the step being counted. They still
  do not block a higher cue.
* A step onto stairs plays `stairs_ping` instead of the surface thud, so
  movement on stairs is a countable ping. The same ping is the presence sound
  while stairs are merely nearby.
* A refused step — pressing into a wall, a closed door or a fence — sounds
  `wall` as well as speaking "Blocked north.". The bump is how the edge of a
  room is found by ear rather than only being told once.

**Only events Emerald is silent about get a cue.** Menus and their cursor moves,
list scrolling, and the start of a battle all have the game's own effects and
music already, so nothing is layered on top of them — a second sound there would
only fight the one the player is already hearing. A sign, the wall clock, a TV or
a trainer standing in front of you makes no sound at all, which is exactly what
these cues are for.

Speech and cues are independent: with "Read game text" off you still get the
cues, and a cue's sentence is only spoken when the cue itself sounds. There is
no player-facing switch that mutes the cues yet — `A11yCues.setEnabled` exists
but nothing calls it — so turning speech off leaves the sounds playing.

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

* Each announcement has its own cooldown in `kCueTable` (in frames, 60 fps), so
  the sentence does not retrigger while you stand next to a door.
* The sound does. While a door, stairs, a person, a sign, an item or an object
  is still in range, that cue's asset pulses about every 30 frames (half a
  second), sound only. Speech stays once. The pulse ignores the announcement
  cooldown and the global gap, and it does not set the gap, so it cannot swallow
  a step or a sentence. **Only one landmark pulses in a given window**: several
  landmarks in range take turns, longest-waiting first, instead of each running
  its own loop — that is what stops a doorway with a person and a sign beside it
  from chiming three times over, and it is why one pulse is not lost behind a
  door that re-arms every frame.
* A global gap of 12 frames separates announcements. Higher-priority cues win
  over a lower one. Footsteps (priority 0) are exempt from being dropped by it.
* A nearby person/item/object is *spoken* again only when it changes (different
  tile or different kind). Standing still does not repeat the sentence.
* A new cue is at least 12 frames (200 ms) after the last one, the longest
  asset is 0.5 s (`map.ogg`), and landmark pulses share a single half-second
  window however many landmarks are in range, so at most four samples are
  sounding at once. The player builds its `SoundPool` with six streams: with
  two, the platform stopped the oldest stream to make room and cut a cue off
  mid-sound (heard as a choppy, half-length cue).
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

Sand, deep ash, the ladder, the berry tree and the stair ping stay synthesized;
the imported set replaces the rest. The generator is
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
| `step_sand.wav` | a longer, lower crunch, 100 ms | `dedb2f44fcc71510a478c328bfc891d655bb64bd` | 4454 |
| `step_ash.wav` | a muffled thump, darker than sand, 80 ms | `3f9e96a74e0c9a1b58763fcad2539a935cd8fccf` | 3572 |
| `ladder.wav` | three short notes, 310 ms | `a4708aab3c0d26738f07cafd4372c22a475712e1` | 13716 |
| `berry_tree.wav` | two bright notes, 250 ms | `5cbec2cfe2c6bd5fcfd6ba4bca8b6ba563e00d0c` | 11068 |
| `stairs_ping.wav` | a clean short ping, 70 ms | `15f679a05b13f680e4bfc0a865f40e81dca69992` | 3132 |

The generator still builds all seven footstep/wall cues; the five that were
replaced by imported sounds are simply overwritten by the import (see below).

### Imported from Pokémon Access

These files come from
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
and it was made deliberately: the owner asked for this cue set by name. The
`common/` files are the older pokecrystal-access tone set.

Levels were matched by `tools/normalize_a11y_sfx.py` after import; the SHA-1s
below are the committed, normalized files.

| File | Upstream | SHA-1 | Bytes |
| --- | --- | --- | --- |
| `door.wav` | `gba/s_door.wav` | `dea82a0d60ed330ef175c35324e70762e40ad888` | 117644 |
| `stairs_up.wav` | `common/s_stairup.wav` | `15c4afa532ce191d7b317056f12dfff342153c39` | 55168 |
| `stairs_down.wav` | `common/s_stairdown.wav` | `b2dfd49ac812998e7d1042e4fd1edf5462b62650` | 55168 |
| `step.wav` | `gba/s_default.wav` | `7fc63b1dc8c2ac6867aced47781720efc538f897` | 35324 |
| `step_grass.wav` | `gba/s_grass.wav` | `40b7c6d11ea8d56c3802a15857746e16ddf1549d` | 35324 |
| `step_water.wav` | `common/s_water.wav` | `bdfa29af2cc6dc808ba6b6c90ef6ed75186ee86c` | 17684 |
| `step_ice.wav` | `common/s_ice.wav` | `57feab406c4661af1b40c710f810c3fcb60d0a58` | 14708 |
| `wall.wav` | `common/s_wall.wav` | `cb11a18ec50f5c85e5b21b207d4f0eba86a2f9b0` | 19772 |
| `ice_crack.wav` | `gba/s_cracked_ice.wav` | `c0dcb8b59bd801b100f3b43b40f335d0a4f324d8` | 141164 |
| `thin_ice.wav` | `gba/s_thin_ice.wav` | `e87ad32bfe446fa9e302178787db859769b344af` | 141164 |
| `waterfall.wav` | `common/s_waterfall.wav` | `00796076906dbe11a0c9bb915629bcc908720a49` | 22266 |
| `fall.wav` | `common/s_hole.wav` | `9ef1428767379f39250421a674b1ac5b10f4716b` | 19888 |
| `menu_click.wav` | `gba/indicator.wav` | `ae3bddaf78e6f23cb7603f10cad09d9d23a358c7` | 58844 |
| `boulder.wav` | `gba/s_boulder.wav` | `3d247cb155d90643eb522941c534134a6834b458` | 72044 |
| `switch.wav` | `common/s_switch.wav` | `db5a8346f408ea333e39c1e1ca2be609f46e0512` | 12512 |
| `menu_click.wav` | `gba/indicator.wav` | `d4e281697db563ce5a248dc36764e3a44a8600e3` | 58844 |
| `boulder.wav` | `gba/s_boulder.wav` | `e4923c1786582f4923ad02bda5ce5b1d42c70ea7` | 72044 |
| `switch.wav` | `common/s_switch.wav` | `e78461543f9976ec1d5f7e2bbfb819d8a5ac11ca` | 12512 |

The layer prefers `.ogg` over `.wav`, so the old `door.ogg`, `stairs_up.ogg`
and `stairs_down.ogg` were deleted when the imports landed; otherwise the
Kenney files would have kept winning and the import would have been inaudible.

### Kenney Interface Sounds (the remaining nine)

The remaining nine files come from one pack, **Kenney · Interface Sounds 1.0**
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
| `map.ogg` | `switch_003.ogg` | `0a7fc8581201c09034c315d0898154b3e7e3e96f` | 9653 |
| `npc.ogg` | `question_001.ogg` | `fcf5f69154431e52fc6a2250c3f40a6678853d89` | 11700 |
| `object.ogg` | `click_002.ogg` | `7bc0eb2c71afe88c77d066b35a0bc75c5ef80fd4` | 4275 |
| `item.ogg` | `pluck_001.ogg` | `c658b24e88542f4cb04029cd3fef0bda8959ecc7` | 6317 |
| `target.ogg` | `tick_001.ogg` | `4a02fc8e21a4db678c3f082f4ea8c4904bcde72c` | 4497 |
| `ok.ogg` | `confirmation_001.ogg` | `778f174aeb2eb8c2e456bfdb9ab5b50bb766a911` | 8968 |
| `fail.ogg` | `error_001.ogg` | `82b764e3bcaf2c0ae3b4d17e469f662e94aa9818` | 7373 |

The originals are 44.1 kHz mono Ogg Vorbis, between half a second and a second
and a half long, and are copied unmodified — only the names change. The Kenney
`door.ogg`, `stairs_up.ogg` and `stairs_down.ogg` were retired when the imported
set replaced them. Whole directory: about 896 KB.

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
| `ladder` / `berry_tree` | `TONE_DTMF_8` / `TONE_DTMF_0` |
| `stairs_ping` | `TONE_DTMF_8` |
| `npc`, `object`, `sign` | `TONE_PROP_BEEP` |
| `trainer` | `TONE_PROP_ACK` |
| `step`, `step_grass`, `step_sand`, `step_water`, `step_ice`, `step_ash` | `TONE_DTMF_1`, `_2`, `_3`, `_4`, `_5`, `_7` |
| `wall` | `TONE_PROP_NACK` |
| `ice_crack` / `thin_ice` | `TONE_DTMF_7` / `TONE_DTMF_8` |
| `waterfall` | `TONE_DTMF_0` |
| `fall` | `TONE_DTMF_S` |
| `menu_click` | `TONE_DTMF_5` |
| `boulder` | `TONE_DTMF_9` |
| `switch` | `TONE_DTMF_P` |

Missing assets are logged once per name (`no asset for cue '…'`) and the tone
takes over from then on. `tools/check_cue_coverage.py` walks `kCueTable` on
every APK build and fails it if a row has neither a packaged file nor a row in
this table, so the fallback list is enforced, not just described.

## Adding a cue

1. Add a row to `kCueTable` in `src/accessibility/emerald_cues.cpp`: name,
   asset name, cooldown in frames, priority, description.
2. Drop the audio in `android/app/src/main/assets/a11y/sfx/<asset>.ogg` — or add
   the cue to `tools/make_a11y_cues.py` and generate it, which keeps the
   provenance trivially clean.
3. Record its source, author, license, link and SHA-1 in the tables above.
4. Give it a fallback tone in `A11yCues.java` and a row in the fallback table
   above, so a missing asset stays audible and identifiable. CI runs
   `tools/check_cue_coverage.py` and fails the build without both.
5. Call `play_cue(Cue::YourName)` from whichever detector sees the event.

Nothing else changes: the desktop/headless build logs
`[emerald:a11y] cue: <name> (<asset>)` for every cue, so the mapping is testable
without a device.
