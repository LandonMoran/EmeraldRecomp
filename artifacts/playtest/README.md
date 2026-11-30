# Playtest evidence

Everything in this directory is harness code and the runs it produced. The
**status** those runs support lives in one place: [`docs/PLAYABILITY_AUDIT.md`](../../docs/PLAYABILITY_AUDIT.md).
The harness itself (TCP commands, drivers, what still needs a device) is
documented in [`docs/PLAYTEST.md`](../../docs/PLAYTEST.md) and, for the gym and
environment puzzles, [`docs/PUZZLE_PLAYTEST.md`](../../docs/PUZZLE_PLAYTEST.md).

## How a transcript is produced

A run is **one harness process, one append-mode transcript**. The driver opens
the emulator over TCP (port 19892), loads a checkpoint, and drives the pad with
held directions; every line it records is either its own note (`[tag] ...`) or a
line the **game actually printed**, taken from the accessibility speech ring and
stamped with the utterance's frame (`[tag f143613] Door two steps south-east. ...`).

Two rules make the transcripts quotable as evidence:

- **The ring outlives a checkpoint load and its frame stamps restart**, so a
  session is given a monotonic `seq` floor at start-up; anything logged before
  the run began can never be quoted as this session's speech.
- **Nothing is inferred.** A claim of "the player bought five balls" is backed by
  a pocket read (`[(0, 4, 5)] (carrying 5)`, raw bytes quoted), not by a hope
  that the menu presses landed.

## Keeping progress: start the emulator with `--save`

The in-game SAVE works, but whether the battery reaches disk depends on the
launch. `flush_save()` writes only when a save path is configured, and a
headless session never runs the outer frame loop - with `--tcp` the frames are
stepped by `tcp_debug_server::run()` (`gbarecomp/src/runtime/runtime.cpp:3015`,
`ctx.step` at `:2943`), so the periodic flush at `:5234` never fires and the
flush is exit-only (the comment there says exactly that). So:

```
./build/EmeraldRecomp --bios gbarecomp/bios/bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 --frames 40000000 \
  --save artifacts/playtest/emerald.sav variants/emerald/game.toml
```

and end the session with the TCP `{"cmd":"quit"}` rather than killing the
process: the exit flush writes the 128 KB flash image then. Verified 2026-11-29
(`reports/save-restart.txt`): saved in Littleroot Town, quit, relaunched with
the same `--save`, and the title menu offered `CONTINUE, NEW GAME, OPTION,
PLAYER, B` with `TIME 0:02 BADGES 0`; loading it came back in `LITTLEROOT TOWN`.
A hard kill loses everything since boot in this mode.

## Making a saved game out of a checkpoint

Checkpoints are savestates, and a session that loads one cannot be driven the
way a normal boot can. The battery file can, though: load the checkpoint, save
in the game (START → SAVE → YES → A), then end the session with `quit`. The exit
flush writes the 128 KB flash image the checkpoint was carrying, so the next
launch with `--save` offers `CONTINUE` for *that* save - badges, party, bag and
all - in a session the pad can drive. Verified twice on 2026-11-29
(`reports/save-from-checkpoint.txt`): `mossdeep-go` → SAVE (`SAVING… DON’T TURN
OFF THE POWER.`, `A saved the game.`) → quit → relaunch offered `TIME 1:11
BADGES 4` and CONTINUE came back inside the gym at (6,35).

## Reaching a room, a counter or a shoreline on purpose

Getting to the thing being tested is most of the work, so it is data, not
bumping into walls:

* `pad.force_map(group, num, x, y)` writes **map tiles** (the coordinates
  `emerald_dev_state` reports). Do not add the object-event `+7` offset - doing
  that teleports the player inside a wall, where every direction is blocked and
  the room reads `Puzzle. Boxed in.`
* After any forced map load, call `{"cmd":"emerald_dev_free"}`. The load leaves
  `PLAYER_AVATAR_FLAG_CONTROLLABLE` clear, so the pad is ignored until the bit
  is written; the command reports `before`/`after` (`1` → `33`).
* `water.shore(layout, near=(x, y))` returns the passable tile closest to `near`
  that has water in front of it, plus the side to face, read from the tileset's
  `metatile_attributes.bin` behaviour byte. `water.tiles_with(layout, "MB_PC")`
  finds every tile with a named `MB_*` behaviour - the Pokémon Center's PC, for
  one, which is metatile 4 of the *primary* `building` tileset and not a sign.
  The behaviour byte is `attrib & 0xFF`, using the layout's own primary and
  secondary tilesets; the header's enum is one ahead of the tables, which is
  why `behaviour_names()` subtracts one.
* Fishing is a bag action, not a field press: opening the START menu, BAG, the
  KEY ITEMS pocket (Right does not switch pockets on this build, Left does) and
  OLD ROD -> USE is what puts a rod in the water. `water.WATER` is 0x0F/0x10/0x11/
  0x14: 0x10 is what Route 104's pond is made of and what the bite proved, and the
  wider set the first version used included waterfalls and puddles whose shore
  tile is a dive spot where A does nothing.
* `party_build.py --add [--slot N]` writes one extra party member (slot 1 is
  the second slot) with its own personality and checksum. The daycare wants two
  left behind after a deposit, so it needs three; the contests and the doubles
  gyms need two. These slots have no species name of their own, which is why a
  contest MC may announce `A’s !`.
* `emerald_dev_give(item, qty, pocket)` puts an item where the game keeps it:
  `items`, `poke balls`, `tm/hm` (the default), `berries`, `key items`. It
  answers with the slot and the count read back through the save's XOR key.

## The transcripts the audit quotes

| Transcript | What it proves |
| --- | --- |
| [`reports/travel-walk.txt`](reports/travel-walk.txt) | Route 101 ↔ Oldale Town walked both ways; `New area. Oldale Town.` / `New area. Route 101.` at the border |
| [`reports/catch-final.txt`](reports/catch-final.txt) | Catching, end to end in one session: five balls bought, counter exited, Route 116 reached, `A used POKé BALL!`, `Gotcha! POOCHYENA was caught!`, the Pokédex lines, and the pocket re-read 5 → 4 |
| [`reports/catch-party.txt`](reports/catch-party.txt) | The same run with the party read afterwards: `party count 1` → `party count 2`, the caught level 8 Pokémon in slot 1 beside the starter |
| [`reports/catch-pokeball.txt`](reports/catch-pokeball.txt) | The party dump taken straight after the first catch (three slots, third a level 3 Poochyena) |
| [`reports/travel-route-cues.txt`](reports/travel-route-cues.txt) | Travel by name: `Route 116 east.` before the crossing, `New area. Route 116.` after it; doors that say what they lead to; the sign cue and its text |
| [`reports/target-cue.txt`](reports/target-cue.txt) | The navigation-target cue: arm a tile, step onto it, `You have arrived.` |
| [`reports/cues-closeout.txt`](reports/cues-closeout.txt) | The `sign`, `item`, `target` and `ok` cue rows with the spoken line each one accompanies |
| [`reports/bag-items.txt`](reports/bag-items.txt) | Bag pockets and contents by name (`TMs and HMs. TM03, 1 of 7, 1 in the bag.`) |
| [`reports/cues.txt`](reports/cues.txt) | The raw `cue: <name> (<asset>) + speak: <line>` log the cue layer writes |
| [`reports/shop-catch.txt`](reports/shop-catch.txt) | Shopping and the first catch attempt, before the counter-exit fix |
| [`reports/rustboro-walk.txt`](reports/rustboro-walk.txt), [`reports/dewford-walk.txt`](reports/dewford-walk.txt), [`reports/fortree-walk.txt`](reports/fortree-walk.txt), [`reports/petalburg-walk.txt`](reports/petalburg-walk.txt) | The walk-and-fight gym runs: trainers, leaders, badges and TMs |
| [`reports/mauville-four-plates.txt`](reports/mauville-four-plates.txt), [`reports/mauville-wattson.txt`](reports/mauville-wattson.txt) | Mauville's four plates pressed in one visit, then Wattson beaten |
| [`reports/lavaridge-full-walk.txt`](reports/lavaridge-full-walk.txt), [`reports/lavaridge-flannery.txt`](reports/lavaridge-flannery.txt) | Lavaridge's pits, vents and ledges, then Flannery |
| [`reports/sootopolis-leader.txt`](reports/sootopolis-leader.txt), [`reports/mossdeep-leader.txt`](reports/mossdeep-leader.txt), [`reports/mossdeep-walk.txt`](reports/mossdeep-walk.txt) | The two water gyms' leaders, and the statue walk that stops short of a solution |
| [`reports/trick-house-4.txt`](reports/trick-house-4.txt), [`reports/trick-house-4-door.txt`](reports/trick-house-4-door.txt) | Trick House puzzle 4 by ear: the corridor boulder pushed east, the trainer fought, the scroll read (`A memorized the secret code written on the scroll.`), then the locked door (`…“Write the secret code here.”`) |
| [`reports/boulder-line-fix.txt`](reports/boulder-line-fix.txt) | The boulder line corrected: the same pinned boulder that said `Push east: open.` now says `Push east: a wall.` |
| [`reports/seafloor-boulder.txt`](reports/seafloor-boulder.txt) | The same push in a dungeon: Seafloor Cavern Room 1, `Boulder west. Push west: open. You have Strength.`, boulder moved (5,11) → (4,11) |
| [`reports/cue-trainer-sight.txt`](reports/cue-trainer-sight.txt) | `A trainer has seen you.` the frame a trainer's line of sight reaches the player, a beat before the battle intro |
| [`reports/cue-shoal-tide.txt`](reports/cue-shoal-tide.txt) | Shoal Cave's tide in the area line (`… Low tide. The lower cave is open.` / `… High tide. The lower cave is flooded.`) and a flip underfoot (`The tide has come in.`) |

Newer transcripts keep the frame stamps the speech ring reported; older ones
were written before the `seq` floor existed, which is called out in the audit
wherever it matters.

## The drivers

| Script | What it does |
| --- | --- |
| [`catch_final.py`](catch_final.py) | Walk to the Mart, buy, leave the counter, reach grass, throw from the bag, catch, read the party back |
| [`travel_cues.py`](travel_cues.py) | The travel row and the sign / item / target / ok cue rows in one session |
| [`pad.py`](pad.py) | The TCP pad: input, scenes, nav, speech (`flush_speech` logs every new utterance once) |
| [`navwalk.py`](navwalk.py) | Walk loop with refused-edge learning, pad and battle guards |
| [`maps.py`](maps.py) | `map.bin` blocks, collision, object tiles, path finding |
| [`party.py`](party.py) | Reads `gPlayerParty` slot by slot; boosts stats for test parties and never the level byte |
| [`mossdeep_solve.py`](mossdeep_solve.py) | The first Mossdeep model, kept for the record: it measured a rotation that is not there |
| [`mossdeep_arrows.py`](mossdeep_arrows.py) | The Mossdeep model that matches the engine - statues translate along their arrows, switches fire underfoot - and its 40-step solver |
| [`mossdeep_run.py`](mossdeep_run.py) | Solved walker for Mossdeep with live collision reads; wanders between rooms when the board changes, see the audit |
| [`mossdeep_board.py`](mossdeep_board.py) | The walk that closed the gym: plans every step off `emerald_dev_statues` (the mod's own board) and fights Tate & Liza |
| [`mossdeep_go.py`](mossdeep_go.py) | Earlier attempt with a tracked board; superseded by `mossdeep_board.py` |
| [`sootopolis_ice.py`](sootopolis_ice.py) | Walks the ice floor's seven-tile pocket to the first staircase (1 + 7 = 8) and captures the counter speaking |
| [`field_cues.py`](field_cues.py) | Faces a Strength boulder from three sides in Trick House puzzle 4 and reads the Trick House and Sky Pillar rooms out of the build |
| [`trick_house.py`](trick_house.py) | Plans a Trick House puzzle on the room's own collision grid and walks it from the entrance warp to the exit warp |
| [`boulder_walk.py`](boulder_walk.py) | Solves a Strength-boulder room as a push puzzle (state = player + boulder tiles), drives the plan on the pad, re-reads the live object table after every press, fights trainers on the way, and reads the room's scroll. Also handles same-map warp chains (`--map-json`) |
| [`field_rooms.py`](field_rooms.py) | Loads each untested field room (Seafloor Cavern, Victory Road, Mt Pyre, New Mauville, Shoal Cave, Abandoned Ship, Sootopolis B1F) and asks the build what it says there |
| [`sootopolis_ice_route.py`](sootopolis_ice_route.py) | Simulates the ice rule from the map's behaviors; kept for the counter/search work |
| [`mossdeep_walk.py`](mossdeep_walk.py) | Earlier resumable variant of the same walk; superseded by `mossdeep_go.py` |
| [`sootopolis_refight.py`](sootopolis_refight.py) | Re-fights Juan on the healed party so the badge, TM and Pokénav lines land in the transcript (the first capture wrote no speech) |
| [`checkpoints.py`](checkpoints.py) | Save-state checkpoints (`checkpoints/*.json` + `.state`) used to start runs near a puzzle |

The rest are older one-mechanic runners kept because the audit's gym rows were
produced with them.
| [`field_moves.py`](field_moves.py) | Grants the HMs, sets the badges, teaches slot 0 Cut/Surf/Strength/Rock Smash through the party cipher, and presses A on the Trick House tree |
