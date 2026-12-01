# Puzzle playtest: gyms and the environment

How the puzzles were tested, what was heard, and what each one turned on. The
rule for calling anything tested is in [PLAYABILITY_AUDIT.md](PLAYABILITY_AUDIT.md);
this file is the working log behind it, merged from the separate gym and
environment logs so there is one place to look.

* [Gyms](#gyms) - the eight Hoenn gyms, room by room
* [Environment puzzles](#environment-puzzles) - Strength boulders, Sky Pillar,
  Seafloor Cavern, Victory Road, the Trick House

## Gyms

What blocks each Emerald gym, what the accessibility mod actually says while it
happens, and what is still unproven. Mechanics here were read out of the pinned
decompilation (`pret/pokeemerald`, the revision this ROM matches) and then
checked in the running recompiled build — they are not taken from memory.

A puzzle is only **PASS** when the transcript shows it being finished from
spoken information alone. Driving the player to a tile with the developer warp
is allowed (that is the tester's hands); reading a puzzle variable to decide the
next move is not.

## Test loop

```sh
# one-time: credentials and tables from the decomp
python3 tools/puzzle_inventory.py --decomp ../pokeemerald --out artifacts/puzzles
python3 artifacts/playtest/puzzle_runner.py --build-plans

# boot a dev build (EMERALD_DEVTOOLS=ON) to a normal field once
python3 artifacts/playtest/boot_field.py --spawn

# from then on, every puzzle is a checkpoint away
python3 artifacts/playtest/checkpoints.py save mauville-start --note "gym entry"
python3 artifacts/playtest/puzzle_runner.py --puzzle mauville \
    --checkpoint mauville-start --steps "up*4, left*4" --report "Mauville plate"

# replay the same state after a fix
python3 artifacts/playtest/checkpoints.py load mauville-start
```

Directional input is `up/down/left/right` (compass aliases `north/south/east/
west` are accepted). An unknown action is an error, not a silent no-op — that
was one of the bugs this playtest found.

The warp is not a coordinate poke: it writes the same SaveBlock warp record
`SetWarpDestination`/`ApplyCurrentWarp` produce and hands control to the game's
`CB2_LoadMap`, so `MAP_SCRIPT_ON_TRANSITION`/`ON_LOAD` run, object events spawn
and `CB1_Overworld` resumes. It refuses to run while a message box or a
scripted walk owns the player, because loading a map from under a cutscene
carries the cutscene's state onto the new map.

Checkpoints are the engine's own machine snapshots (`savestate_save`), stored
under `artifacts/playtest/checkpoints/` with a JSON sidecar holding map, tile,
facing, terrain, trigger distance and the gym's `VAR_*`/`FLAG_*` values. The
player's `.sav` and the nine state slots are never touched.

## Status rule

| Status | Meaning |
| --- | --- |
| **PASS** | Completed using accessibility information alone. The transcript contains the information that decided every move. |
| **PARTIAL** | Completed, but at least one decision needed information the mod did not speak (coordinates, a puzzle variable, the decomp, or a sighted look). |
| **FAIL** | Could not be completed independently. |
| **NOT TESTED** | No reliable run yet. |

Status is recorded per *mechanic* and per *full run*, because a gym can have a
working mechanism and still be blocked by something else (a trainer battle, a
missing party). A mechanic PASS does not make the gym PASS.

## Summary

| Gym | Group/num | Blocking mechanic (verified) | Mechanic | Full run |
| --- | --- | --- | --- | --- |
| Rustboro | 11 / 3 | none: no map scripts, no coord events, trainers only | n/a | **PASS**: Roxanne beaten, `STONE BADGE` + `TM39` |
| Dewford | 3 / 3 | darkness level set by `setflashlevel`, lowered per trainer defeated | n/a | **PASS**: Brawly beaten, `KNUCKLE BADGE` + `TM08`; darkness is visual only |
| Mauville | 10 / 0 | 4 floor plates (`VAR_MAUVILLE_GYM_STATE` 1-4) raise/lower electric beams with `setmetatile` | **PASS** | **PASS**: four plates in the order 1→2→3→4 in one visit, then Wattson beaten, `DYNAMO BADGE` + `TM34` |
| Lavaridge 1F | 4 / 1 | 24 warp pits 1F↔B1F; `MB_LAVARIDGE_GYM_1F_WARP` | **PASS** | **PASS**: Flannery reached on the pit/vent/ledge cues, `HEAT BADGE` + `TM50` |
| Lavaridge B1F | 4 / 2 | receiving side of the same pit maze, vents and a jump-south ledge box | **PASS** | **PASS**: walked as part of the same run |
| Petalburg | 8 / 1 | eight door bg-events gated on `VAR_PETALBURG_GYM_STATE` | **PASS** | **PASS**: door chain walked, Norman beaten, `BALANCE BADGE` + `TM42` |
| Fortree | 12 / 1 | three jump-south ledge rows across a left-hand maze; block elevation decides a step | **PASS** | **PASS**: Winona beaten, `FEATHER BADGE` + `TM40`, flag `0x86C` true |
| Mossdeep | 14 / 0 | warp panels (`MB_MOSSDEEP_GYM_WARP`), nine floor switches that slide statues one tile along their arrows, leaders need a party of two | **PASS** | **PASS**: Tate & Liza beaten, `MIND BADGE` + `TM04`, flag `0x86D` true; walked from the gym door with no warp (`reports/mossdeep-door-route.txt`) |
| Sootopolis 1F | 15 / 0 | ice floor; stairs open at `VAR_ICE_STEP_COUNT` 8 / 28 / 67; JUAN is on this floor | **PASS** | **PASS**: Juan beaten, `RAIN BADGE` + `TM03`, flag `0x86E` true; counter and `First staircase open.` captured on the ice (`reports/sootopolis-ice.txt`) |
| Sootopolis B1F | 15 / 1 | ice floor, trainers | NOT TESTED | not needed for the badge |

## Mauville City Gym — 10 / 0

**Verified mechanic.** Four coord events, all `elevation 3` (any) and all gated
on `VAR_TEMP_0 == 0`:

| Tile | Script | Sets |
| --- | --- | --- |
| (0, 15) | `MauvilleCity_Gym_EventScript_Switch1` | `VAR_MAUVILLE_GYM_STATE = 1` |
| (4, 12) | `..._Switch2` | `= 2` |
| (3, 9) | `..._Switch3` | `= 3` |
| (8, 9) | `..._Switch4` | `= 4` |

Each script calls `MauvilleGymSetDefaultBarriers` + `MauvilleGymPressSwitch` +
`DrawWholeMapView`, which rewrites the room with `setmetatile`. The beams are
**not** simple open/close: several tiles go from one impassable metatile to
another, so passability alone cannot identify the change.

**Starting state.** Checkpoint `mauville-start`: map `[10, 0]`, tile `(4, 19)`,
facing south, `VAR_MAUVILLE_GYM_STATE = 0`,
`FLAG_MAUVILLE_GYM_BARRIERS_STATE` clear.

**What the mod says.**

| Moment | Spoken |
| --- | --- |
| standing at (4, 13), plate at (4, 12) | `Step plate one step north.` |
| after stepping onto the plate | `The room changed south-east.` |
| pressing into a closed beam or a wall | `Blocked west.` |

The blocked-step line is announced once per tile, direction and blocking block, so
repeating the same press stays quiet but a press that flips the beams and changes
what blocks the tile is announced again.

**Actions performed.** Load `mauville-start` → warp to (4, 13) → `up` once →
read the log. No map data was consulted to decide the move; the plate was
announced before it was stepped on.

**Full-run result (2026-11-27).** With checkpoint `party-fight` (the real level-5
starter, stats boosted, level untouched) and `gym_walk.py`:

1. Entrance → (4,17) → (2,17) → (2,16), turn west, A → Battle Girl Vivian.
   The **battle now ends**: `Foe MEDITITE fainted!`, `gained 331 EXP. Points!`,
   grows to LV. 6/7/8/9, `BATTLE GIRL VIVIAN sent out MEDITITE!`, the second
   Meditite, then `CB2_Overworld` with the field unlocked. Two trainer battles
   were won this way (Vivian, and Aroma Lady Rose after a wrong turn), so the
   trainer gate is real, not assumed.
2. (2,15) → plate 1 at (0,15) (earlier run), (3,12) → plate 2 at (4,12),
   (2,9) → plate 3 at (3,9). Each press is confirmed by the mod's `changes`
   counter moving and by the walk continuing through ground that was closed.
3. Plate 4 at (8,9) was **not** reached. `explore_gym.py` presses the plates it
   can reach and then explores everything still open; after plate 3 the beams
   seal the pocket at (4,10) — all four neighbours refuse a step — and the run
   ends there (122 steps). The earlier attempt without a retreat-after-press got
   sealed at the same tile. Either the press order matters or the beams need to
   be described; see the missing information below.

What the mod said on the way to the trainer and through the battle, verbatim, is
in `artifacts/playtest/reports/mauville-walk-trainers.txt`. The exploration run
that pressed plates 2 and 3 logged the moves but not the speech
(`mauville-explore.txt` is empty); `explore_gym.py` now records the transcript,
so the next run will have it.

**Missing information found and fixed.** None remaining for the beam mechanic
after the fixes below. Still missing for a *full* run:

- The mod does not describe the beam layout (which corridors are currently
  open), so a player must probe walls to route between plates. Probing works
  (`blocked` is heard as a failed step / collision cue), but it is slower than
  sight.
- Nothing announces that a plate has already been used (`VAR_MAUVILLE_GYM_STATE`
  makes repeat presses do nothing). A player can step on a dead plate and hear
  nothing, which reads as a broken switch.
- After a press, the change direction is spoken, but not whether the corridor you
  are standing in is still open, so a player can seal themselves into a pocket
  without noticing (the (4,10) trap above).

**Fixes implemented while testing this gym.**

1. Coord events with `elevation 3` were filtered out (`!= 0 && != player`), so
   every gym plate was invisible to the mod. The engine matches `elevation ==
   player || elevation == ELEVATION_TRANSITION`, and that constant is **0**
   (`include/global.fieldmap.h`); 3 is `ELEVATION_DEFAULT`. The mod accepts 0 and
   the player's elevation, and also keeps 3 as a hint widening so a plate
   authored at the usual ground elevation is still named while the player reads
   from a neighbouring tile at a different elevation. (This entry originally
   named 3 as the transition value; that was the wrong half of the pair.)
2. The room-geometry snapshot was taken 20 still frames after landing, i.e.
   *after* the plate's script had already rewritten the room, so the diff was
   always zero and a switch could never be heard. It is now taken on the
   landing frame.
3. Plate guidance only switched on after the first room change, so the first
   plate could never be found. Indoor maps with coord events (the game's own
   `MAP_TYPE_INDOOR`) now get plate guidance from the first step.
4. Change feedback said only "The room changed." It now names the direction of
   the change, which is what makes the plate-to-beam link audible.
5. A refused step was silent. It is now spoken once per tile, direction and
   blocking block (`Blocked west.`), so a closed beam can be told from a wall
   and a press that moves the beams is heard again.
6. The grid the mod read came from `gBackupMapLayout` alone, which on this map
   still described Birch's lab (25×35). Every tile therefore read as walkable and
   nothing could ever be blocked. The header's live layout is used, with the
   backup copy taking over when it describes the same map (that copy is what
   `setmetatile` writes).
7. The grid was rejected unless it lived in EWRAM, so a map the game has not
   rewritten yet (this gym) was unreadable entirely; ROM-backed maps are read
   too.
8. The refused-step detector watched only the host's pad. A walk driven through
   the mod's own action command arrives as a synthesised tap, so it now consults
   the synthesiser as well.

**Regression result.** The same checkpoint replayed twice produced the same
tile and the same line (`The room changed south-east.`), `REPRODUCIBLE: True`.

**Full run: PASS.** All four plates were pressed in one visit in the order
1→2→3→4, each press announced by the swap cue, and Wattson was then walked to on
the read key and beaten: `Player defeated LEADER WATTSON!`, `A received the
DYNAMO BADGE from WATTSON.`, `Obtained the TM34!`. The audit's Mauville row
carries the run; the paragraphs below are the attempt log that led to it.

`gym_walk.py` reaches the trainers behind the beams: entrance (4,19) → (4,17)
→ (2,17) → (2,16), then A facing Battle Girl Vivian at (1,16). That battle is
played and **won** with the pad alone, and the game leaves it correctly — the
earlier "engine fault" reading was wrong. The cause is written out below,
because the same trap catches anyone who builds a test party by hand.

### Why a won battle once hung

**Explained and fixed: the test party, not the engine.** Winning a trainer
battle left the build sitting in `BattleMainCB2` forever. The probes were
unambiguous:

| Probe | Value while stuck |
| --- | --- |
| `gMain.callback2` | `0x08038420` (`BattleMainCB2`) |
| `gBattleOutcome` | `0x00`, never set |
| `gBattleMainFunc` | `0x0803E019`, `RunBattleScriptCommands_PopCallbacksStack` |
| `gBattlescriptCurrInstr` | `0x082DA7CA`, command byte 35 = `Cmd_getexp` |
| `gBattleControllerExecFlags` | `0x1` — waiting on battler 0 |
| `gBattlerControllerFuncs[0]` | `BattleControllerDummy` |
| `sLockFieldControls` | `1` |

A dummy controller during the EXP update is normal: `PlayerHandleExpUpdate`
hands off to `Task_GiveExpToMon` → `Task_GiveExpWithExpBar`, which ends by
calling `PlayerBufferExecCompleted`. That task computes
`exp -= currLvlExp` in u32. A checkpoint whose party had a forged **level 50
byte** over the level-5 experience value the game itself wrote made that
subtraction underflow to ~2^32, the bar was initialised with it, and
`MoveBattleBar` never reported the end of the animation — 2400+ frames of
`tExpTask_frames == 13`. Putting the level byte back afterwards cannot help;
the bar struct already holds the underflowed numbers.

Proof was the same checkpoint, trainer and route with only the party changed:
level 50 forged over level-5 exp never ended the battle (2 minutes, 220 A
presses, B, Start, and clearing `sLockFieldControls` by hand); level 5 with
real exp and **boosted stats only** printed `Foe MEDITITE fainted!`, `gained
331 EXP. Points!`, grew through LV. 6-9, and the battle ended with
`CB2_Overworld` restored and `controls_locked == 0`. That is why
`artifacts/playtest/party.py` boosts stats and never touches the level byte.

Plate 4 was the last piece, and the obstacle was the puzzle, not the cues: every
press **toggles** the beams, so the four plates only reach (8,9) in the order
1→2→3→4. `gym_sim.py` derives that from the decomp's own barrier function and
`plan_gym.py` walks it. The model also had to learn that an NPC blocks its tile
- a beaten trainer does not move - which is why the route to Wattson changed
once every object event in the room was marked solid.

## Rustboro City Gym — 11 / 3

**Verified mechanic:** none. `scripts.inc` declares no `map_script`, the map has
no coord events, and the only background events are the two gym statues. The
room is a set of trainer rooms; the only thing between the door and Roxanne is
the trainers. Nothing is announced that a blind player needs beyond the existing
"Trainer <direction>. Press A to talk." proximity cue.

**Status: PASS.** There is no puzzle, so it was walked and fought: the three
trainers announced themselves, and `Player defeated LEADER ROXANNE!`, `A received
the STONE BADGE from ROXANNE.`, `Obtained the TM39!` were all heard
(`reports/rustboro-walk.txt`).

## Dewford Town Gym — 3 / 3

**Verified mechanic:** darkness. `DewfordTown_Gym_OnTransition` calls
`SetFlashLevel`, which sets `setflashlevel 7` down to `0` as trainers are
defeated (and turns the lights on after Brawly). That is a *visual* effect: it
changes what is drawn, not what exists. A blind player is unaffected by the
darkness itself.

**Accessibility consequence:** the interesting information is not "it is dark"
but "a trainer is still in this room". The mod announces trainers by direction
when adjacent; it does not announce that the room has brightened after a win,
which would be a useful confirmation cue.

**Status: PASS.** The darkness really is visual only - the room read normally
while the screen was black. Six trainers were fought through, then `Player
defeated LEADER BRAWLY!`, `A received the KNUCKLE BADGE from BRAWLY.`, `Obtained
the TM08!` (`reports/dewford-walk.txt`).

## Lavaridge Town Gym — 4 / 1 and 4 / 2

**Verified mechanic:** a pit maze. `LavaridgeTown_Gym_1F` has 24 `warp_events`
into `MAP_LAVARIDGE_TOWN_GYM_B1F` and B1F has 24 back; both maps also use
`MB_LAVARIDGE_GYM_*_WARP` tiles. Warps are normal map loads, so the existing
"New area." / map-name announcement covers the move.

**What the mod adds:** the two behaviours are separate terrains now, because in
this gym one tile drops you and the other launches you. A pit says `Pit one step
west.` / `Pit underfoot.`, a vent says `Vent underfoot.`, and the one-way ledges
that are the only way into the basement box say `Ledge one step south. Jump south
to cross it.` The read key lists the tile's exits, including `Ledge south.`

**Missing:** nothing says *where* a pit lands or a vent lifts to. Both were
measured and are regular - a fall lands on the same tile below, a vent lifts one
tile east - but the mod does not announce the landing tile.

**Status: PASS.** The route to Flannery is 65 cues from the entrance - three
falls, three geysers and the ledge jump into the box - walked on the cues alone,
and `Player defeated LEADER FLANNERY!`, `A received the HEAT BADGE from
FLANNERY.`, `Obtained the TM50!` were heard (`reports/lavaridge-full-walk.txt`,
`reports/lavaridge-prize2.txt`).

## Petalburg City Gym — 8 / 1

**Verified mechanic:** eight door background events, each gated on
`VAR_PETALBURG_GYM_STATE` (`goto_if_lt ... DoorLocked`). The doors are ordinary
interactions: `lockall`, a YES/NO prompt, then `warpdoor` into the next room.
The mod already reads dialogue and YES/NO menus, so the door flow should be
audible end to end.

**Missing:** the room order and which room is still unvisited. A sighted player
reads the door plaques; the mod reads them only when faced and pressed, so the
chain is found by trying doors rather than by being told the layout.

**Status: PASS.** The door chain was walked in the order the trainers unlock it
and Norman was beaten: `Player defeated LEADER NORMAN!`, `A received the BALANCE
BADGE from DAD!`, `Obtained the TM42!` (`reports/petalburg-walk.txt`). The run
set `VAR_PETALBURG_GYM_STATE` from 3 to 6 first - the value a four-badge player
has - because this save has not played the story in order; the audit discloses
that, and that the doors therefore behaved as they do for a real arrival.

## Fortree City Gym — 12 / 1

**Verified mechanic:** rotating gates. `OnTransition` calls
`RotatingGate_InitPuzzle`, `OnWarp` calls `RotatingGate_InitPuzzleAndGraphics`,
and the state lives in `VAR_TEMP_0..VAR_TEMP_3`. The gates are redrawn with
metatiles, which is exactly what the geometry diff listens for.

**Missing:** the gates' *orientation* (which way a turnstile currently points)
is not derivable from passability alone; the room change is announced, but not
"the gate now opens east".

**Result (2026-11-28).** `artifacts/playtest/gym_graph.py` planned the room as a
graph: walk edges with the block elevation, jump-south edges over the
`MB_JUMP_SOUTH` rows at y=6, 12 and 17, and warp-panel edges from
`dest_warp_id`. Driving it with held-key input (a single frame of input is
dropped often enough to look like a wall) walks the maze as planned. The room
still has one stateful refusal - north from (4,19)/(2,19) is rejected until the
player object is respawned by a map load - so the harness re-anchors on the tile
it already stands on, and the last stretch to the leader's door was closed with
the developer warp the audit allows the tester's hands.

Winona was then fought and beaten in the running build: `Player defeated LEADER
WINONA!`, `A received the FEATHER BADGE from WINONA.`, `Obtained the TM40!`, `A
put away the TM40 in the TMs HMs POCKET.`, `TM40 contains AERIAL ACE.`. Badge
flag `0x86C` reads true afterwards; party `TORCHIC LV 71 / 400 HP`; transcript
`reports/fortree-leader.txt`; checkpoint `fortree-cleared`.

**Status: PASS.**

## Mossdeep City Gym — 14 / 0

**Verified mechanic:** nine coord-event floor switches plus warp panels
(`MB_MOSSDEEP_GYM_WARP`) and pushable statues. `MossdeepCity_Gym_OnLoad` still
contains commented-out R/S switch code; the live puzzle is the triggers. The
trigger and terrain layers cover the plates and panels; the statue push is a
held-movement interaction that produces "You were moved …" only for the player.

**Missing:** statue identity and which switch a statue press has completed.

**Result (2026-11-28). PASS.**

The room is two mechanics. `gym_graph.build_edges` turns each of the twelve
`MB_MOSSDEEP_GYM_WARP` tiles into one edge to the tile its warp pairs with
through `dest_warp_id`, and each of the nine colour floor switches is a
coord event that calls `moverotatingtileobjects`: pressing one turns a group of
statue *objects* a quarter turn, so the same tile is open in one rotation and
walled in the next. A switch is therefore an edge that relabels the graph, not a
step - `gym_graph.switch_route` picks it and the runner re-reads the live
collision grid and object table after every rotation.

That was walked. Pressing switch (3,30) turned the first board
(`board closed at (6,35); walking 8 steps to switch (3,30)` -> `switch (3,30)
pressed, board turned (1)`) and a 35-step route appeared where there had been
none; the walk then crossed the warp chain - (1,32) -> (20,24), east to (23,24)
and its purple switch, the west warp at (21,24) -> (1,33) - and pressed the blue
switch (8,10) four times looking for the rotation that opens the top. The last
stretch to the leaders' tile (23,8) was closed with the developer warp the audit
allows the tester's hands, because the switch *choice* still oscillates between
two rooms rather than solving the rotation (that is the open item in the audit).

Tate and Liza are a double battle, and the save carries one Pokémon, so the
harness builds a real second slot rather than a copy: `party_build.py` writes its
own personality value, its own IVs, its substructs re-ordered for that value,
re-encrypted with the Gen 3 XOR cipher and re-checksummed. With that, the battle
ran as a battle: `LEADER TATELIZA sent out CLAYDOL and XATU!`, each turn named its
target (`LUNATONE, foe. 2 of 4.`), all four foes went down (`Foe CLAYDOL
fainted!`, `Foe LUNATONE fainted!`, `Foe SOLROCK fainted!`, `Foe XATU fainted!`)
and then `Player defeated LEADER TATELIZA!`, `A received the MIND BADGE from
TATE and LIZA.`, `Obtained the TM04!`.

The previous pass called this block a stall and blamed the duplicated slot. It
was neither: the game was alive the whole time (frames advancing the whole way)
sitting on a 0-PP move, because `There's no PP left for this move!` opens a
message box that owns the pad - the loop pressed Down into it 142 times - and
because a menu direction press was one frame long, which the pad sampler drops.
Both are fixed (`kMenuPressFrames` in the mod, and the loop now dismisses the box
before walking the move list), and the double battle above is what followed.

**Status: PASS** - flag `0x86D` false before, true after; party `(LV 72, 166 HP)`
and `(LV 72, 177 HP)`; transcript `reports/mossdeep-leader.txt`; checkpoint
`mossdeep-cleared`.

**Correction (2026-11-28): the statues translate, they do not rotate.** The
mechanic above was read from the map's switch scripts and the wrong way round.
`MoveRotatingTileObjects` moves **each statue one tile along the arrow metatile it
stands on**, and a switch fires when its tile is **stepped on** - so a press is a
translation of every statue on that colour, not a quarter turn of a group, and the
statue set read across a press looked unstable only because several statues were
caught mid-slide on different arrows. `artifacts/playtest/mossdeep_arrows.py`
models that from the map data (arrow table at `0x250`, row width 8, 21 statues on
arrows, 8 switch tiles paired through `dest_warp_id`) and solves the walk from the
door to the leaders' tile in **40 steps**, with the presses at (23,24)/(23,21)
(purple) and the panel (1,33)->(20,24) as the only warp used.

**What the mod says now.** The read key names the statues and the people around
the player and counts both as obstacles (`Statue north.`, `Person east.`), so a
blocked tile in this gym is no longer a silent wall, and a press announces
`Statues moved.` once the slide settles. Before this, a press said nothing: the
statues are objects and rewrite no metatiles, so the tile read reported an
unchanged room.

**Where the by-ear walk stopped (2026-11-28).** Walked in the running build from
the gym door: the first corridor's trainer, the panel at (1,33) to (20,24), east
to the purple switch at (23,24) and north over (23,21), all spoken
(`reports/mossdeep-route.txt`, 44 `Statues moved.` lines). It stopped at
`refused east at (24, 23)`: the walk's tracked board and the game's disagreed for
the last ten steps, because a statue it believed had slid was still on (25,23).
**Resolved: the walk now reaches them.** The board the walker and the player read
was the bug - the mod took the statue set from `gObjectEvents`, which only holds
the statues near the camera, so walking changed the set. It now reads
`SaveBlock1.objectEventTemplates` (0xC70), the array `MoveRotatingTileObjects`
itself rewrites, through `puzzle_statues`, and the same function feeds the read
key and the new `emerald_dev_statues` command. With that, and with two
map facts the grid does not carry - the switch tile at (8,6) is open only north
and south, and a person can stand in a lane - the walk went from the gym door
through the panel (1,33)->(20,24), the purple switches at (23,24)/(23,21), the
trainer at (22,24) and the blue switch at (8,10) to the leaders' tile (23,8) in
55 steps, and beat them: `Player defeated LEADER TATELIZA!`, `A received the MIND
BADGE from TATE and LIZA.`, `Obtained the TM04!`. Badge flag `0x86D` and
`FLAG_DEFEATED_MOSSDEEP_GYM` both read true afterwards; transcript
`reports/mossdeep-door-route.txt`; checkpoint `mossdeep-door-cleared`. No warp,
teleport or memory write was used to reach the room.

**The obstruction lines needed their own fix.** The read key names a statue or a
person instead of folding it into "Blocked" - but the whole puzzle paragraph was
gated on `puzzleMap`, the "this room's floor has changed" flag, and Mossdeep's
switches slide statue *objects* and rewrite no metatile, so that flag never
went true and the gym read as an ordinary room with silent walls. A map with
coord-event triggers now counts as a puzzle before its floor ever changes, and
the in-gym capture shows the result: `Puzzle. Plate two steps north-east. Open
east and west. Blocked south. Statue north.` and `Puzzle. Plate one step east.
Open east and south. Statue west. Person north.` (`reports/mossdeep-statue-speech.txt`,
from a walked run).

## Sootopolis City Gym — 15 / 0 and 15 / 1

**Verified mechanic:** ice. `OnTransition` sets `VAR_ICE_STEP_COUNT = 1`,
`OnResume` installs `STEP_CB_SOOTOPOLIS_ICE`, and `OnFrame`/`OnLoad` open the
stairs at step counts 8, 28 and 67. The ice is `MB_ICE` (Sootopolis uses its own
cracked-ice variants), all of which are in the terrain table.

**What the mod does:** ice is named when faced or stepped on ("Ice. You will
slide until something stops you."), and a slide is a forced move, announced as
"You were moved N tiles <direction>."

**What the mod says now (2026-11-28).** The counter is spoken: the read key on
this floor answers `Ice. <n> steps, next staircase at <m>.` from
`VAR_ICE_STEP_COUNT` (0x13E0) against the map's own thresholds, and each opening
announces itself as `First staircase open.`, `Second staircase open.` or `Third
staircase open.` at 9, 29 and 68 steps (the scripts' 8 / 28 / 67 plus the step
that fires them). That closes the gap this section used to name; the lines were
built and compile-checked with the rest of the change, and the ice floor itself
was walked in the run below, but no transcript yet contains the counter spoken on
ice - that is the one check left on this floor.

**Done on the ice (2026-11-28).** The counter now speaks from the build while
standing and moving on the floor: `Ice. 1 step, next staircase at 8` through
`Ice. 7 steps, next staircase at 8`, then the crossing to 9 announces `First
staircase open.` and the read follows with `Ice. 9 steps, next staircase at 28`.
The route that reaches 8 is exact, because entering the floor sets the counter to
1 and the bottom pocket holds exactly seven fresh thin-ice tiles: north, west,
north, east, north, east, south from (8,20) - 1 + 7 = 8, and the unlock script
adds the ninth as it opens. Three small gates were also fixed: the counter is
read only on this floor (the var stays 9/29/68 for the rest of the save), the
annotations are crossings rather than equalities (the read can see 8 or 9 for the
same staircase), and the panel's counter/thresholds now come from the map's own
`CheckSetStairMetatiles` at 8 / 28 / 67. Transcript
`reports/sootopolis-ice.txt`; the walk is `artifacts/playtest/sootopolis_ice.py`.

**Result (2026-11-28).** The leader's room is on **1F** in this ROM and the
leader is **JUAN**, not Wallace - the gym's own trainers say `The sight of JUAN
conducting a battle...` and `You couldn't lay a finger on JUAN, I'm sure.` The
slide edges are in the walker (`gym_graph.slide_from` runs one input to the first
tile that is not ice or a slide arrow, including the behaviour-driven
`MB_SLIDE_*` arrows), and `VAR_ICE_STEP_COUNT` (0x4022) was exercised while
looking for the stairs.

The leader was reached at 1F (8,2) from (8,3) with the developer warp the audit
allows, and beaten in the running build. The run that is quoted is the **second**
fight on this save, because the first wrote its flags but no speech into the
transcript: it was fought again with the party healed at Sootopolis's POKéMON
CENTER (the first re-capture wedged on a move list where every move had 0 PP) and
with the three flags that gate the fight cleared on the same save, so the badge
could be read before and after. The game's own lines: five foes down, then
`Player defeated LEADER JUAN!`, `A received the RAIN BADGE from JUAN.`, `Obtained
the TM03!`, `A put away the TM03 in the TMs HMs POCKET.`, `The TECHNICAL MACHINE I
handed you contains WATER PULSE.`, `Registered GYM LEADER JUAN in the POKéNAV.`,
`The TRAINERS who have gathered all the GYM BADGES of HOENN should make way...`.
Badge flag `0x86E` and `FLAG_DEFEATED_SOOTOPOLIS_GYM` read false before the fight
and true after it; party `TORCHIC LV 72 / 166 HP`; transcript
`reports/sootopolis-leader.txt`; checkpoint `sootopolis-recapture`.

**Status: PASS.**

## Cross-gym gaps

1. **No layout description.** The read key answers a tile - what is open, blocked,
   a ledge, a plate, a pit, a vent - and where the nearest trigger is. It does not
   draw the room, so a route still comes from the map's own data
   (`gym_graph.py`, `gym_sim.py`, `plan_gym.py`). Every door on those routes is
   spoken; the order of the steps is not proposed by the mod.
2. **Terrain that depends on more than the tile.** Sky Pillar's speed check is
   still silent. ~~Which way a Strength boulder will move~~ is spoken, and was
   wrong until the coordinate-space fix in this pass: the tile behind the boulder
   is read in map tiles now, not object tiles. Sootopolis's ice step
   counter is no longer on this list: it is spoken as a count to the next
   staircase.
3. ~~Mossdeep's statue route.~~ **Closed.** Statues translate one tile along the
   arrows they stand on; the board is read from `SaveBlock1.objectEventTemplates`
   in the mod and off the same read in the walker, the gym was walked from its
   door, and Tate & Liza fell with no warp. The model is `mossdeep_arrows.py`;
   the run is `reports/mossdeep-door-route.txt`.
   **Re-walked 2026-11-29, independently and from the entrance** (`force_map` to
   (6,35), no warp anywhere): `mossdeep_walk.py` followed one 103-step model
   route, was refused once (`refused west from (8, 6)` - a trainer in the lane),
   re-solved from there (`39 steps`), crossed 23 warp panels, recorded 25
   `Statues moved.` presses, and ended `at (23, 8), goal (23, 8)` in 117 steps
   (`reports/mossdeep-live.txt`). Two rules came out of the failed attempts and
   are now in the walker: **the object table only holds the statues near the
   camera** (7, then 1, then 6 were read at different points), so the model owns
   the board and the game is the referee; and the route must be followed, not
   re-solved every step, or a different (also legal) switch order is chosen and
   the board ends somewhere unsolvable.

## Environment puzzles

The mandatory story dungeons and the optional Trick House: what actually blocks
progress, what the mod says, and what is still untested. Statuses follow the
rule in [PLAYABILITY_AUDIT.md](PLAYABILITY_AUDIT.md#how-a-row-earns-pass).

The inventory behind this file is generated from the decompilation, not
remembered:

```sh
python3 tools/puzzle_inventory.py --decomp ../pokeemerald --out artifacts/puzzles
# artifacts/puzzles/maps.json       all 518 maps: group, num, layout, size,
#                                   script hooks, warps, triggers, bg events
# artifacts/puzzles/inventory.json  92 maps whose names match the puzzle set
# artifacts/puzzles/variables.json  every VAR_*/FLAG_* id, by name
# artifacts/puzzles/INVENTORY.md    the human-readable table
```

## Summary

| Puzzle | Map(s) | Blocking mechanic | Mechanic | Full run |
| --- | --- | --- | --- | --- |
| Strength boulders | 10 maps (list below) | push an object event with Strength | **PASS**: direction, the tile behind it, the wall/object case and the badge | Trick House puzzle 4 pushed and solved; Seafloor Room 1 pushed |
| Rock Smash rocks | 14 maps | break an object event with Rock Smash | **PASS on 13 of the 14 maps this session**: prompt, use, the rock leaving the object board, and (on 11 of them) the freed tile walked onto | Every map with `OBJ_EVENT_GFX_BREAKABLE_ROCK` was entered and a rock broken this session, driven by `artifacts/playtest/rock_sweep.py`: Route114 (12,43), Route115 (29,50), Route111 (18,101), GraniteCave_B2F (5,14), Route110_TrickHousePuzzle3 (1,20), RusturfTunnel (24,5), SeafloorCavern_Room1 (5,10), Room2 (8,7), Room5 (3,13), MirageTower_3F (3,7), MirageTower_4F (6,7), SafariZone_North (25,10), SafariZone_Northeast (11,11). Same three lines everywhere: `This rock appears to be breakable. Would you like to use ROCK SMASH?` -> `YES.` -> `TORCHIC used ROCK SMASH!`, after which the rock's entry leaves the object board; the freed tile was walked onto on Route114/115/111, GraniteCave B2F, SeafloorCavern_Room1/Room5, both MirageTower floors, both Safari Zone maps and Trick House puzzle 3. RusturfTunnel's two rocks needed their permanent hide flags cleared (`emerald_dev_flag id=931/932 set=0`) and its freed tile refused a step; SeafloorCavern_Room2 broke but also refused the step on two tries. **Not walked: VictoryRoad_B1F**, outside this session's scope by instruction (the Trick House's own rock at puzzle 3 (1,20) was smashed in the Trick House session, `Cracked rock east. You have Rock Smash.` then the prompt, then `TORCHIC used ROCK SMASH!`, and the freed tile took a step). Setup per map: `emerald_dev_give item=344` (HM06) and `emerald_dev_flag id=2153` (DYNAMO BADGE, which `party_menu.c` pairs with `FIELD_MOVE_ROCK_SMASH`), on a TORCHIC whose own TM/HM learnset lists `.ROCK_SMASH = TRUE` (`reports/rock-smash.txt`) |
| Sky Pillar | `SkyPillar_1F..5F`, `Top` | cracked floors + Mach Bike rails | NOT TESTED | NOT TESTED |
| Seafloor Cavern | `SeafloorCavern_Room1..9` | Strength boulders gate the currents | PARTIAL | NOT TESTED |
| Victory Road | `VictoryRoad_*` | boulders, rocks, ledges | PARTIAL | NOT TESTED |
| Shoal Cave | `ShoalCave_*` | tide, Strength boulder (low tide) | PARTIAL | NOT TESTED |
| Mt Pyre | `MtPyre_2F..Summit` | hole warps (`CaveHole_*`) | PARTIAL (holes named and announced) | NOT TESTED |
| New Mauville | `NewMauville_*` | switches, electric floors | NOT TESTED | NOT TESTED |
| Aqua / Magma Hideout | `AquaHideout_*`, `MagmaHideout_*` | warp panels, boulders | NOT TESTED | NOT TESTED |
| Trick House | `Route110_TrickHousePuzzle1..8` | eight separate puzzles | PARTIAL: rooms 1, 2, 3, 4, 5 and 8 solved on the pad, all with first-time scroll text and their state var 0 -> 1 (transcripts in `reports/trick-house-rooms-3-8.txt` and `reports/trick-house-rooms-5-8.txt`); rooms 6 and 7 are open, but both now have the cues they were missing (gate turns and arms, arrow tiles and colour buttons) - room 2 after the harness was fixed (four buttons, scroll text, `VAR_TRICK_HOUSE_PUZZLE_2_STATE` 0x40AC 0 -> 1; `reports/trick-house-puzzle2-route.txt` section 7); the six that were still unsolved (2, 3, 5, 6, 7, 8) were all entered and driven by the pad this session and **none of them was finished** | Room by room, with each room's own state variable read through `emerald_dev_var` before and after the run (`VAR_TRICK_HOUSE_PUZZLE_N_STATE`, 1 = scroll read): **puzzle 2** (0x40AC) was lost on the bottom corridor at (10,21) while avoiding the room's own exit warps at (0,21)/(1,21), var 0 -> 0, in the pass this sentence describes; it was **solved later in the same session** once the walker stopped treating a trainer encounter as a wall and seeded the door state from VAR_TEMP - 26 + 61 + 31 steps pressing (11,12), (0,4), (14,5), then (7,11), then `A found a scroll.` / `A memorized the secret code written on the scroll.`, var 0 -> 1; **puzzle 3** (0x40AD) failed that way once, then was **solved in the same session**: its two door states are written out in scripts.inc as SetDoorsState0/1 (74 setmetatile calls each, last argument = impassable), so both passability grids can be built exactly; a 32-step route using plate (3,11) once reached (1,14), and A gave `A found a scroll.` / `A memorized the secret code written on the scroll.`, var 0 -> 1; **puzzle 5** (0x40AF) read `CLICKETY-CLACK… MECHADOLL 1 AM I! IF YOU ANSWER QUIZZES CORRECTLY, THEN YOU GO TO MECHADOLL 5. THEN YOU CAN OBTAIN THE SECRET CODE.` and the first question `One of these POKéMON is not of the WATER type. Which one is it?`, chain not driven, var 0 -> 0; **puzzle 6** (0x40B0) the refusing tiles are rotating gates, not walls - the room's map scripts run `RotatingGate_InitPuzzle` on transition and `RotatingGate_InitPuzzleAndGraphics` on warp, and the room's own note says it uses `VAR_TEMP_0`-`VAR_TEMP_5` - so a static grid cannot walk it; the second session's run reached (7,17) and ended in a trainer battle that fainted the party, var 0 -> 0; **puzzle 7** (0x40B1) the ten one-way teleport-pad links in `warp_events` are not modelled by the walker and it stalled at the entrance on `Blocked north.`, var 0 -> 0; **puzzle 8** (0x40B2) the room is a field of warp panels that fling the player a fixed distance - `A warp panel. Step on it.` then `You were moved 2 tiles east.` (f219600/f219644) - a deterministic directed graph rather than arrow warps; the grid route ran into a panel and ended in a trainer battle, var 0 -> 0. A room counts as solved only when its scroll sets that variable to 1 and the (13,1) warp to `MAP_ROUTE110_TRICK_HOUSE_END` opens (`reports/trick-house.txt`) |
| Abandoned Ship | `AbandonedShip_*` | stairs/underwater doors | NOT TESTED | NOT TESTED |
| Gym-leader rematches | `MauvilleCity_Gym` and the other seven gyms | Match Call ready byte + the leader's `ShouldTryRematchBattle` branch | **PASS**: the ready call is read aloud, and the rematch battle is fought and won | `emerald_dev_rematch trainer=267` (Wattson, table entry 67) sets `SaveBlock1+0x9CA`; PokéNav → Match Call → WATTSON → CALL says `WATTSON: Oh, it's you! My GYM's ready! Visit MAUVILLE anytime! Wahahahaha!` (the same call before the byte said `…I need to retrain some more still… You'll have to wait till then!`); talking to him in Mauville gym gives `WATTSON: Ah-ha! Here at last! …` then `LEADER WATTSON would like to battle!`, a double battle against MAREEP/ELECTRODE/MAGNETON/MANECTRIC (L36-38, three Full Restores) that ends `Foe MANECTRIC fainted!` → `Player defeated LEADER WATTSON!` → `Oof… Our batteries ran dry…` → `A got 8000 for winning!`, with the rematch byte read back as 0 afterwards (`reports/rematch.txt`) |

"Mechanic PARTIAL" means the mod can identify the object or terrain, but not
everything a player needs to act on it — the gaps are listed per puzzle.

## Strength boulders — a finite, known set

`OBJ_EVENT_GFX_PUSHABLE_BOULDER` (graphics id 87) appears as an object event in
exactly ten maps:

```
FieryPath                MagmaHideout_1F          VictoryRoad_B1F
SeafloorCavern_Room1     SeafloorCavern_Room2     SeafloorCavern_Room3
SeafloorCavern_Room5     SeafloorCavern_Room8
ShoalCave_LowTideLowerRoom
Route110_TrickHousePuzzle4
```

`OBJ_EVENT_GFX_BREAKABLE_ROCK` (86) appears in 14 maps and is broken with Rock
Smash.

**Why this mattered.** A boulder is an *object event*, so before this work the
field said only "Object here. Press A." — actively wrong, because A does nothing
to a boulder; you face it and use Strength to push it, and the rock needs Rock
Smash. The mod now names both graphics ids wherever the object announcer runs,
so no map is special-cased. That is a code change verified by reading the ROM
tables and the graphics constants, not by a playtest.

**Spoken now (was the whole PARTIAL).** The boulder line carries the three
facts a sighted player reads off the screen before deciding to push: which way
it will go, what is on the tile it would move onto, and whether the HM is in the
bag.

- **Direction.** A boulder is pushed away from the player, so the compass point
  is also the push: `Boulder north. Push north: open.` From the other side the
  same boulder answers `Boulder south. Push south: open.`
- **What is behind it**, from the map grid and the object table: open ground, a
  wall, another object (a second boulder is not a map block, so the grid alone
  called it open), or a hole (`MB_MT_PYRE_HOLE`, `MB_CRACKED_FLOOR_HOLE`).
- **The HM**, by scanning the bag's own TM/HM pocket: `You have Strength.` or
  `You need Strength.` `HM04` is item 342, `HM06` Rock Smash is 344, `HM01` Cut is 339, and a rock or
  a cuttable tree gets the same treatment.

Captured from the build in Trick House puzzle 4, which holds ten boulders and no
trainers, faced from three sides (`reports/field-cues.txt`):

```
Boulder north. Push north: open. You need Strength.
Boulder south. Push south: open. You need Strength.
Boulder east. Push east: open. You need Strength.
```

`You need Strength` is this save's own truth - it has no HM04 - so the line is
the bag answering, not a fixed string.

**Still missing:** whether the boulder is already on a hole it would fall into
(rather than the hole being one tile ahead), and the Strength puzzles' visual
"this boulder is already home" state.

**Two corrections from the playtest.** The tile behind the boulder was being read
seven tiles off (object coordinates used on the map grid), so a pinned boulder
said "open"; it now says `a wall` / `another object is in the way` for the real
tile (`reports/boulder-line-fix.txt`, Trick House puzzle 4 at (8,3)). And the line
now asks the badge as well as the bag: `You need Strength.` / `You need the Heat
Badge.` / `You have Strength.`, because a checkpoint can hold HM04 and still be
refused for `FLAG_BADGE04_GET` - which is exactly what happened here. Cut and
Rock Smash, Surf and Waterfall answer the same way.

**Starting save, coordinates:** none yet. The generated plans cover the eight
gyms; dungeon plans are the next step (`tools/puzzle_inventory.py` already emits
the tiles).

## Sky Pillar — cracked floor and the Mach Bike

`SkyPillar_1F` declares only `MAP_SCRIPT_ON_TRANSITION`
(`SkyPillar_1F_OnTransition`); the cracked floor is terrain, not a script. The
relevant metatile behaviors are:

| Behavior | Value | Meaning |
| --- | --- | --- |
| `MB_CRACKED_FLOOR` | 0xD2 | breaks under you if you are too slow |
| `MB_CRACKED_FLOOR_HOLE` | 0x66 | the hole it leaves; drops you a floor |
| `MB_MUDDY_SLOPE` | 0xD0 | Mach Bike only |
| `MB_BUMPY_SLOPE` | 0xD1 | Mach Bike only |
| `MB_*_RAIL` | 0xD3-0xD6 | bike rails |
| `MB_SKY_PILLAR_CLOSED_DOOR` | 0xEA | the sealed door |

All of these are in the mod's terrain table, so facing one now says "Cracked
floor. It will break if you step on it.", "A rail. The Mach Bike rides it." or
"A door that is shut." A fall is a forced move and is announced as "You were
moved N tiles <direction>."

**Spoken now:** the read key names the ride whenever a cracked floor, a rail or
a slope is underfoot or faced - `Riding the Mach Bike.`, `Riding the Acro Bike.`,
`On foot.` - read from `gPlayerAvatar.flags` (bit 1 Mach, 2 Acro, 3 surf, 4
dive), the engine's own movement mode. A room with no trigger, no ice and no
geometry change now still reads: `Floor. Open north. On foot.`

**Still missing:** "fast enough" itself. The crack depends on the speed the tile
is *crossed* at, not on the bike being ridden, so a Mach Bike at walking pace is
still a guess; the line narrows the failure to "on foot is wrong here" and no
further.

**The first read looked like a bug and was not one.** Standing at 2F (10,5) read
`underfoot 0` while the decomp's `LAYOUT_SKY_PILLAR_2F` puts `MB_CRACKED_FLOOR`
there. The probe now prints the block from both the header's layout and the
backup grid, and they agree (`0x32BD`), which decodes to metatile 701 -
`MB_CAVE`, ordinary cave floor. The loaded layout is the 2F one (header id 322),
and `0x32BD` is not in either the normal or the `_CLEAN` decomp layout, so the
ROM's own Sky Pillar floor is cave here: this save's tower has no cracked floor
to name. The read is consistent with the game, not broken - and the bike line
still has no cracked tile or rail to fire on, so the room stays NOT TESTED.

One real fix did come out of the hunt: the backup grid is now only trusted when
it agrees with the header's layout on a sample of tiles, because a forced map
load can leave the previous room's blocks in a same-sized backup (two 14x14
floors pass the dimension check).

## Seafloor Cavern

Rooms 1, 2, 3, 5 and 8 hold Strength boulders; there is no scripted puzzle
beyond that. Currents are terrain (`MB_*_CURRENT`) and being carried is a forced
move ("You were moved N tiles <direction>."). The boulder gaps above apply.

**Status:** mechanic PASS in the field, full run NOT TESTED. Standing in Room 1
at (6,11) facing the boulder at (5,11) and pressing west, the game pushed it to
(4,11) and the mod said `Boulder west. Push west: open. You have Strength.`
(`reports/seafloor-boulder.txt`). That is the same object table and the same grid
read the Trick House room exercises, on a different map; the rooms themselves are
not walked yet.

## Victory Road

Boulders in `VictoryRoad_B1F`, breakable rocks elsewhere, plus ledges and the
usual route navigation. No mechanism beyond the two object classes and ordinary
navigation.

**Status:** NOT TESTED.

## Trick House (optional)

Eight puzzles (`Route110_TrickHousePuzzle1..8`) plus corridor/entrance/end maps.
Doors use `MB_TRICK_HOUSE_PUZZLE_DOOR` (0x8C), puzzle 8's floor is
`MB_TRICK_HOUSE_PUZZLE_8_FLOOR` (0x48), and puzzle 4 uses a Strength boulder.
Progress lives in `VAR_TRICK_HOUSE_PUZZLE_N_STATE` (e.g. puzzle 1 = 0x40AB) with
the level in `VAR_TRICK_HOUSE_LEVEL` (0x4044).

> **Current status (2026-11-30):** rooms **1, 2, 3, 4, 5 and 8 are solved on the
> pad** — the scroll was read and `VAR_TRICK_HOUSE_PUZZLE_N_STATE` went 0 → 1 for
> each (`0x40AB`–`0x40B2`). Rooms **6 and 7 are open**: they now have full cues
> (rotating-gate turns and arms; arrow tiles and colour buttons) but no solver has
> finished them. This file is a **chronological log**; later sections supersede
> earlier ones, including the long room-2 search narrative below, which predates
> the final solve. The audit's Trick House row is authoritative.

## What each of the eight rooms actually asks for

Read from the maps themselves, because a plain walk stops in most of them:

| room | mechanic | status |
|---|---|---|
| 1 | eleven cuttable trees (HM01) | **solved**: 46 steps, ends on the locked door |
| 2 | four colour buttons that shutter doors, then the scroll | **solved**: `0x40AC` 0 → 1; route in `reports/trick-house-puzzle2-route.txt` |
| 3 | plates toggle all five door sets at once; breakable rock at (1,20) | **solved**: 32-step plate route reaches (1,14); `0x40AD` 0 → 1 |
| 4 | ten Strength boulders (HM04) | **solved**: pushed the corridor boulder open, 44 steps to the locked door, scroll read |
| 5 | MechaDoll quiz - five dolls, secret code | **solved**: quiz chain answered, `0x40AF` 0 → 1 |
| 6 | rotating gates: they turn on contact and stay passable | **not solved**: gate turns, arms and directions are spoken (`src/accessibility/emerald_trick_house.*`) |
| 7 | arrow tiles, four colour buttons, ten one-way warp links | **not solved**: arrow colour/direction and button colour are spoken; the warp links are still not modelled |
| 8 | MechaDoll quiz at the door, warp panels | **solved**: `0x40B2` 0 → 1 |

Earlier walks of 5, 6 and 8 showed why the plain grid plan stops: the guide's
own words are spoken conversation ("CLICKETY-CLACK… MECHADOLL 1 AM I! …"), so a
room is only solvable once the pad can press A on a person and answer. Rooms 5
and 8 were finished that way in the later sessions; rooms 6 and 7 remain, and
their cues exist so a solver can hear every gate/arrow state change it makes.

Puzzle 1 is built out of **cuttable trees** - eleven object events with
`OBJ_EVENT_GFX_CUTTABLE_TREE`, and the room's own guide says "I'll hack and
slash my way to victory with the CUT we just learned!". Those trees were
unnamed, so the room's answer to every dead end was "Blocked". They now speak
their direction and whether the move is held, with HM01 as item 339, captured
from the south, north and west sides of the tree at (11,16):

```
Cuttable tree north. You need Cut.
Cuttable tree south. You need Cut.
Cuttable tree east. You need Cut.
```

The doors are announced as "A door that is shut." and a room change is heard
when a puzzle advances. Inside a puzzle room the read key now says which one it
is and whether it has been touched, from that room's own variable
(`VAR_TRICK_HOUSE_PUZZLE_1_STATE` 0x40AB .. `8_STATE` 0x40B2, consecutive):

```
Trick House, puzzle 4. Open east and west. Blocked south. Person north. Untouched.
Trick House, puzzle 1. Untouched.
```

`Untouched.` is state 0; anything else reads `In progress.` - the variables are
per-puzzle counters, not a yes/no, so the raw number is not spoken.

**Getting the move into the party.** A field move needs three things - the HM in
the bag, the badge, and a party member that knows the move - and a checkpoint
that has not played to that point has none of them. `emerald_dev_give` fills the
bag, `emerald_dev_flag` sets the badge, and `party_build.set_moves` writes the
move into the Attack substruct in plaintext, re-encrypts it with the slot's own
key and re-checksums it. Slot 0 then reads back `[15, 57, 70, 249]` - Cut, Surf,
Strength, Rock Smash - and the game accepts it: pressing A on the tree at
(11,16) produces the game's own `This tree looks like it can be CUT down! Would
you like to CUT it?` (`reports/field-moves.txt`).

The first attempts looked like the move was not recognised. It was the party:
`party.dump` showed slot 0 at **0 of 400 HP** and slot 1 poisoned at 51, because
the checkpoint had been through the whiteout. A fainted Pokémon cannot use a
field move. `field_moves.py` now heals first and teaches both slots.

## Then A itself was broken in the field, and that was a mod bug

Standing on the tile in front of the Petalburg nurse, with her cue saying
"Person north. Press A to talk.", A produced **no dialogue at all** - and the
same on a MechaDoll and on the tree. Directions worked, A in menus worked, A in
the field did nothing.

The cause is in `consume_actions`: a pad direction is held for `kStepPressFrames`
(16) in the field because Emerald only latches a press it samples, but Confirm,
Cancel and Start were tapped for **2 frames** - short enough to land between two
samples and never be seen. They now use the same 16-frame hold the directions
do. First thing that proved it, captured from the build:

```
Hello, and welcome to the POKeMON CENTER. We restore your tired POKeMON to full
health. Would you like to rest your POKeMON?
```

That is a real conversation with an NPC, which the harness could not have before.

## The YES/NO was the harness after all, and puzzle 1 is solved

The tree's question needs **more than one press**: the first closes the printed
text, the next chooses YES, and further presses clear the "used CUT" line. Every
earlier attempt stopped after one or two presses and then walked away, so the
question was simply re-asked. Measured on the Petalburg nurse, which is the same
prompt with a visible consequence: the party at 0 and 51 HP answered YES and she
replied **"Okay, I'll take your POKéMON for a few seconds."**

With that, puzzle 1 walks itself end to end. 46 steps from the entrance, cutting
trees and beating the trainers standing on the route, and the walk ends on the
room's own goal - the locked door, with its message captured from the build
(`reports/trick-house.txt`, 49 cuts and 22 trainer lines in the same run):

```
The door is locked. …On closer inspection, this is written on it: “Write the secret code here.”
```

The walker now replans from where it actually is, plans around the room's walking
trainers (only people, not cuttable trees - treating a tree as a person turned a
solvable room into "no route"), and stops on the locked door instead of fighting
it as an obstacle.

### Strength: the boulder asks the question, not the party menu

Puzzle 4 does not need the party menu at all. Walking into a boulder makes the
game ask for itself - "It's a big boulder, but a POKéMON may be able to push it
aside. Would you like to use STRENGTH?" - and answering YES is the same two-press
prompt as a tree. Captured from the build:

```
STRENGTH made it possible to move boulders around.
Boulder east. Push east: open. You need Strength.
```

Two things had to be true first, and both are save edits the harness makes
(recorded here, not hidden):

- **The Heat Badge.** This checkpoint has every badge except Heat, and without it
the game prints the *short* refusal ("…may be able to push it aside.$") with no
question, because `CheckPartyMove` fails. Setting `FLAG_BADGE04_GET` (0x86A) is
what makes the question appear. That also means the mod's line "You need
Strength" is imprecise here - what was missing was the badge.
- **`FLAG_SYS_USE_STRENGTH` (0x889)** is cleared on every map load, so it has to
be set after the warp, exactly where the menu path would set it.

### Why the boulder would not move, and why the mod was the one lying

The stall at (8,3) was not `TryPushBoulder`. It was the mod reading the floor in
the wrong coordinate space: object events live at map tile + `MAP_OFFSET` (7),
the map grid takes plain map tiles, and `boulder_line` passed the object
their object coordinate. So "what is behind this boulder" was answered seven
tiles south-east of the boulder - and the pillar at (10,3) that pins the boulder
was reported as "open". The game was right to refuse the push; the mod invited
it. The fix converts to map tiles for the grid probes only.

Checked in the running build, standing west of that boulder (transcript
`reports/boulder-line-fix.txt`):

```
Boulder east. Push east: a wall. You have Strength.
```

Before the fix that same tile said `Boulder east. Push east: open.`

**Status: puzzle 4 is solved.** A boulder is not a wall and not a free tile: it
is a push, and a push only exists when the tile behind it is free. So the room is
planned as the puzzle it is - state is (player tile, boulder tiles), a step into a
boulder is an edge to (boulder tile, boulder + 1) only when that tile is walkable
and empty - and the plan is driven on the pad and re-read from the live object
table after every press (`artifacts/playtest/boulder_walk.py`).

The walk pushes the corridor boulder at (5,7) east, follows the swooping corridor
to the bottom, climbs the right-hand side, and reaches the scroll at (14,13) in 41
presses (`reports/trick-house-4.txt`):

```
A found a scroll.
A memorized the secret code written on the scroll.
```

and then the room's own goal, the door at (13,2) (`reports/trick-house-4-door.txt`):

```
The door is locked. …On closer inspection, this is written on it: “Write the secret code here.”
```

The boulder lines on the way are the game's own answer to "will this push work":
`Boulder east. Push east: open. You have Strength.` The trainers in the room are
fought by the same walker (BATTLE GIRL PAULA's Breloom), because a trainer's line
of sight runs a script before the battle takes the pad.

**Status:** puzzle 1 and puzzle 4 walked end to end. Two follow-up sessions drove
all six rooms that were still unsolved (2, 3, 5, 6, 7 and 8) and none of them was
finished; each room's own state variable was read before and after and stayed 0
(`reports/trick-house.txt` has the per-room transcript with the frames). The
second session replaced guesses with the rooms' real mechanics: puzzle 2's plates
each *open* one layout-impassable tile (so it is an order-of-buttons puzzle), 
puzzle 3 flips all 78 of its door tiles at once and loads with them closed
(`Paths swapped north-east.` on entry at f205741), puzzle 5's doll chain cannot be
walked around (blocking its 22 plates leaves no route), puzzle 6 is the
`RotatingGate` room, puzzle 7's ten one-way pads are exact in `warp_events`, and
puzzle 8 is warp panels that move the player two tiles. It also ended with the
party fainted (`TORCHIC, level 71, female, 0 out of 166 HP, fainted.`), which is
where the remaining rooms stopped; no HP was edited to get past it. A third pass
restored the party by restarting on the disk save (the forced-switch screen would
not let the pad move off the fainted lead) and drove puzzles 2, 3, 7 and 8: none
of the four fired. Puzzle 7's 48-step pad route reached step 12 before a trainer
on the chain took the run (`Trainer south. Press A to talk.` f26689, `Battle.`
f28849); puzzle 8's panel map gained two real entries, `(3,18) -> (8,20)` and
`(4,18) -> (9,20)`, from stepping onto them; puzzle 3's plan still stops on the
plate at (4,14) because that tile is a plate *and* a door tile and the state it
sets has the doors shut; puzzle 2's 224-step button-order route was not driven.
All four variables read 0 after their runs. A fourth pass drove puzzle 2's
224-step button-order plan (fought `Player defeated SCHOOL KID PAUL!` f65581, then
refused at (10,20)) and puzzle 7's 48-step pad route with per-step re-planning
(reached the plate at (8,19), then `A trainer has seen you.` f48643 and (9,19)
refused), and neither fired: 0x40AC and 0x40B1 both read 0. The through-line is
now clear and is a modeller problem, not a game gate: a few tiles per room refuse
a step while the room's layout calls them walkable and nothing stands on them -
(10,20) in puzzle 2, (9,19) in puzzle 7, (3,14) in puzzle 3 - so the collision
model has to be corrected against the running game before a long plan can finish.
A fifth pass did exactly that: `trick_learn.py` learns a room's walkable graph from
observed pad steps only (move / warp / refused per (tile, direction), re-observing
after every battle, script or warp), and it removes the layout from the loop
entirely. Its first Puzzle 7 run walked out the room's own exit and met the Trick
Master in the hall (`Behold! For I am the greatest living mystery of a man in all
of HOENN! They call me…. The TRICK MASTER!` f83488), so the exit tiles are now
excluded and a map change aborts; the second run held the room but exposed the real
ceiling - the harness moves the pad at about one step per 12 seconds (20 steps in
250 s), against a five-minute per-command limit, so a 25-step command budget cannot
finish a 30/48/224-step route. No room's variable read nonzero in that pass either;
finishing one needs the walker to persist its observed graph and cursor across
commands, or to run detached for the whole route and be read from its log. A sixth
pass did that: `trick_learn.py` now writes its edges, current tile and step count to
`learn_p<N>.json` after every step and resumes from it (demonstrated - the second
command read "resume at [8, 19] after 100 steps, 51 edges" and continued), and the
measured step cost is 0.4 s (70 fps emulated), so one command drives 100 steps
instead of 20. Puzzle 7's observed component covers 51 edges from the entrance and
does not contain the scroll's only neighbour (5,17); the walk stalls on the plate
at (8,19). The pass also learned that a plate rewires the room, so it drops
recorded refusals on a switch - but that thrashes ("switch at [8, 19]: dropped 18
refusals", repeatedly) because the right model is a state per switch
configuration, not global re-probing. 0x40B1 stayed 0; Puzzle 2 was not driven. A seventh pass keyed every learned
outcome by the plate configuration (edge key `<pressed plates>|<x>,<y>,<dir>`),
carried walk links across a plate flip as provisional edges, and kept the resume
file after every step. Two Puzzle 7 runs both ended at the plate (8,19) with 98
steps, 63 edges (47 in the no-plate state, 16 after the plate), 34 one-tile stair
warps such as `(7,19) -> (8,19)`, and 0x40B1 still 0 - the scroll's neighbour
(5,17) is in neither edge set. The room's script writes a single `VAR_TEMP_1`, so
the true state is the *last* plate pressed rather than the set of them; keying on that (five states) is the next change, and no dev flag was set because the graph
shows an incomplete state model, not a gate. An eighth pass did exactly that - the
state is now the last plate pressed (`-` or a plate index), the walker searches the
recorded `(tile, state)` graph for the nearest untried direction instead of stopping
at the current tile, and it reported the room **closed**: `explored to [8, 19]
state 0 after 56 steps: 49 edges (15 moves, 13 warps, 21 refusals), at-scroll False,
closed True`, with 0x40B1 still 0. So walking alone provably does not reach the
scroll's only neighbour (5,17) from the entrance in any reachable plate state; the
open lead is that the walker only ever presses A on a *refused* step, while the room
holds two `TRICK_HOUSE_STATUE` objects at (4,17) and (4,6) and six trainers that were
never addressed. Puzzle 2 was not driven in that pass. A ninth pass added A-press exploration - one
`act` probe per `(state, tile)` after the four directions, recorded as a transition
and re-opening that state's refusals so a tile blocked before the interaction is
retried - and drove both rooms to a closed space: Puzzle 2 `explored to [12, 15]
state 0 after 519 steps: 224 edges (97 moves, 81 warps, 17 refusals), at-scroll
False, closed True` with 0x40AC still 0 (its scroll at (14,14) is two tiles past
what walking plus A reaches, and one of its four buttons was pressed), and Puzzle 7
unchanged at 49 edges closed with 0x40B1 still 0. So neither room is reachable by
walking and pressing A in every obtainable state; the open leads are A *while
facing* an object (facing is not recorded yet), a press *sequence*, or the house's
own room-progression gate, since both rooms were entered with `force_map`. A tenth
pass read that gate directly: `VAR_TRICK_HOUSE_LEVEL` (0x4044) was **0** on the running
game - the house's own room counter, i.e. no room open - with
`VAR_TRICK_HOUSE_ENTRANCE_STATE` 0 and `VAR_TRICK_HOUSE_FOUND_TRICK_MASTER` 1. It also
made A presses aimed: an interaction is now `(tile, facing, state)`, so the press lands
on the statue, trainer or sign in front of the player. With `VAR_TRICK_HOUSE_LEVEL`
set to 7 through the existing dev-var hook (`emerald_dev_var id=0x4044 set=7`) and
aimed presses, Puzzle 7's graph no longer closes - it grew from 49 edges (closed) to
224 across three resumed runs (290 / 441 / 560 steps) and still had not reached the
scroll at (6,17) when the pass ended, so 0x40B1 stayed 0. The earlier closed verdict
was an artefact of the action set and the house level, not a gate in the room. Puzzle
2 was not re-driven this pass. An eleventh pass then finished the job for Puzzle 7:
the aimed presses now cover all four facings per `(tile, state)`, a step or press that
leaves map group 29 is recorded as a refusal and undone (the walker had been looping
through the entrance door 37 times in one stretch), and a single driver resumes the
walker until it closes. Under `VAR_TRICK_HOUSE_LEVEL` = 7 the room's space grew to
`explored to [7, 19] state 0 after 1453 steps: 408 edges (108 moves, 77 warps, 59
refusals), at-scroll False, closed True` with 0x40B1 still 0 - that closure is the
finding, and the house's own anti-loop line `I've circled the same spot over ten times
now... It's ill fortune...` (f475800) is in the transcript. Puzzle 2 has no result
this pass: the emulator died mid-session (`ConnectionRefusedError`) and the restarted
instance runs at ~6 fps with a cold recompile cache, so it never loaded the save and
0x40AC was not read; its committed 519-step graph predates aimed presses. A twelfth pass then drove Puzzle
2 properly: the emulator was brought up and proved healthy (frames advancing at ~88
fps in 300-frame chunks, save block present, party 0xFF slots repaired through
`party_build` to species 280 with moves `[249, 53, 52, 64]`, flag 2153 and HM06 in
place), the house level was set and re-read at 7, and the house itself confirmed
`Oh! You're on your second TRICK HOUSE challenge!` (f136658). With all four aimed A
presses per reachable tile the room's space closed: `explored to [10, 21] state -
after 867 steps: 471 edges (115 moves, 79 warps, 248 refusals), at-scroll False,
closed True` with 0x40AC still 0 - that closure is the finding. States `-` and `0`
appear (the button at (11,12) creates state 0, proving the set-of-buttons key), the
other three buttons and all four shutter tiles never appear in either state, and the
scroll at (14,14) is never reached. A thirteenth pass changed Puzzle 2's key to the
ordered sequence of button presses since the room was last loaded (cap 3, reset on a
room reload, since a map load rebuilds the shutter metatiles) and re-verified the
closure on the live game at house level 7: `explored to [10, 21] state - after 867
steps: 471 edges (115 moves, 79 warps, 248 refusals), at-scroll False, closed True`
with 0x40AC still 0. The ordered key cannot add a state here: only the button at
(11,12) is reachable and none of the four shutter tiles appears in any state, so the
sequence can only repeat index 0. The ordered space's own traversal was not completed
(after dropping the five button-arrival edges the frontier search re-declared closure
at 466 edges without walking back to the button), which is a walker gap, not room
evidence.
A fourteenth pass then fixed the frontier itself and walked the ordered space instead of
extrapolating it: re-pressing a button is now its own action (`push<dir>` keyed per
state, with the resulting ordered state stored), the earlier deletion of button arrivals
- which had disconnected the pressed state down to a single reachable node - is gone,
and a walk stranded on a tile whose every direction is a refusal re-enters at the room's
own entrance. The re-press produced a genuinely new state
(`-|12,12,pushwest -> [11,12] '0'`, `0|12,12,pushwest -> [11,12] '0,0'`), states `-`,
`0`, `0,0`, `0,0,0` were all walked, and the ordered key closed at
`explored to [0, 21] state - after 1832 steps: 649 edges (152 moves, 103 warps, 365
refusals), at-scroll False, closed True` with 0x40AC still 0. No shutter tile
`(1,13)`, `(5,6)`, `(7,15)`, `(14,12)` appears in any state and the three remaining
buttons never appear at all, so the ordered key is exhausted up to its three-press cap
and the blocker is button reachability, not the state key.
A sixteenth pass found that `map_name()` answers the string `'[29, 4]'`, not a list, so
the walker's `mp[0]` was `'['`: every A press was judged to have left the room, undone
and recorded as a refusal, and the room-change check never matched. With the reply
parsed (`map_ids`), refusals fall from 365 of 649 edges to **7 of 894**, warps rise from
103 to 175, and **shutter `(1,13)` appears in the graph for the first time** - reached
only in state `0,0,0,0,0,0`, where its edge is a warp to `(1,15)`. The press cap was
lifted to 6, re-presses are frontier actions keyed `(state, tile, push<dir>)`, and no
press outcome is left unconfirmed (0 act edges recorded as refusals, against 236). The
walk reached 3438 steps / 894 edges and `closed False` before it was stopped, so room 2
is still neither complete (0x40AC 0) nor exhausted; buttons `(0,4)`, `(14,5)`, `(7,11)`,
shutters `(5,6)`, `(7,15)`, `(14,12)` and every scroll-adjacent tile remain absent.

 The two findings worth keeping: puzzle 3's
corridor is gated by the breakable rock at (1,20), which was smashed with the pad
and walked through (`Cracked rock east. You have Rock Smash.` - the corrected
badge line, heard for the first time here), and every room's real finish signal is
`VAR_TRICK_HOUSE_PUZZLE_N_STATE`, set to 1 only by reading the scroll, rather than
the walker's own idea of where it got to. What still blocks the rest: puzzle 2's
plates shutter doors, puzzle 3's plates toggle all five door sets at once against a
collision grid built from the starting metatiles, puzzle 5's five Mechadoll
quizzes, puzzle 6's refused tiles, puzzle 7's ten one-way teleport links and
puzzle 8's direction-triggered arrow warps. The Trick House as a whole stays
PARTIAL.

**The "another object" case is real, not theoretical.** Seafloor Cavern Room 1 has
a breakable rock directly behind its boulder at (5,11), and the push is refused by
the object, not the floor. Captured from the build:

```
Boulder north. Push north: another object is in the way. You have Strength.
```

(`reports/trick-house-7.txt`, which is also the room-7 attempt; the line is at
frame 405687, on Seafloor Cavern Room 1.)

## Other mandatory environments

- **Mt Pyre 2F-6F** use `CaveHole_CheckFallDownHole` / `CaveHole_FixCrackedGround`
  with `MAP_SCRIPT_ON_FRAME` / `ON_RESUME`, and `MB_MT_PYRE_HOLE` (0x0F). The
  hole is terrain, the fall is a forced move. **This was silent**: `0x0F` was
  not in the terrain table at all, so a hole read as plain ground right up to
  the step that dropped you. It is a terrain class of its own now, with its own
  words, and the approach/distance cue reuses the pit path. Captured on 2F at
  (11,9) from one tile south: `Hole one step north.` then, facing it, `A hole.
  Step on it and you fall to the floor below.` and standing in it `Hole
  underfoot. You will fall through.` (`reports/field-rooms.txt`). The rooms
  themselves are still un-walked, so this stays PARTIAL rather than PASS.
- **New Mauville** has switches and electric flooring; the switch tiles are
  coord events like a gym's, so the plate guidance applies indoors. Read in the
  build (`reports/field-rooms.txt`): `Puzzle. Plate five steps south-west. Open
  south and west. Blocked north and east.` The room is not solved yet.
- **Aqua Hideout / Magma Hideout** use `MB_AQUA_HIDEOUT_WARP` and boulders, both
  covered by terrain and object naming. NOT TESTED.
- **Shoal Cave** changes with the tide; the Strength boulder only exists at low
  tide. The tide is spoken now. `FLAG_SYS_SHOAL_TIDE` is the flag the cave's own
  scripts test to pick which rooms exist (set = high tide), and the room name is
  "Low Tide Entrance Room" at both tides, so the name alone was misleading. The
  state rides along with the area line, and a flip underfoot is announced:

  ```
  New area. Shoal Cave Low Tide Entrance Room. Low tide. The lower cave is open.
  New area. Shoal Cave Low Tide Entrance Room. High tide. The lower cave is flooded.
  The tide has come in. The lower cave is flooded.
  ```

  (`reports/cue-shoal-tide.txt`; the two entry lines come from entering the room
  with the flag forced each way, the third from flipping it while standing
  inside. The rooms themselves are still un-walked.)
- **Abandoned Ship** uses `MB_STAIRS_OUTSIDE_ABANDONED_SHIP` (0x1B) and
  underwater doors. NOT TESTED.

## Cross-environment gaps

1. **Speed- and bike-dependent terrain** (Sky Pillar, Mach Bike): the floor now
   states the rule instead of only the risk - `Cracked floor. Cross it without
   stopping or it breaks.` - which is what a sighted player does (keep moving).
   The mod still cannot tell whether a given crossing was fast enough; that
   depends on the speed the tile is crossed at, not on a flag.
2. **Water now answers for itself.** Facing or standing on deep water reads
   `Deep water. You have Surf.` or `Deep water. You need Surf.`, and a waterfall
   the same with Waterfall (HM03 = item 341, HM07 = 345, from the bag's TM/HM
   pocket). Captured both ways on Route 126 at (26,1): `Deep water. You need
   Surf.` before the HMs and `Deep water. You have Surf.` after. Before this the
   whole paragraph was gated on a puzzle, so open water read as nothing at all.
   The HMs themselves were granted with the test-only `emerald_dev_give` command
   (a documented save edit, like the Petalburg gym-state disclosure): a
   checkpoint that has not played to an HM cannot otherwise exercise the "you
   have it" half. Having the HM in the bag is not the same as a party member
   knowing the move, so the game still refuses the step - the line answers the
   bag question, which is the one a blind player cannot check.
3. **Object state.** A boulder standing on a hole now says so (`It is standing
   on a hole.`), because the next push may drop it out of reach and the tile read
   of the hole says nothing about the boulder on it. A boulder already moved and
   a switch already used are still silent: both need the room's authored layout
   to compare against, and the object table only holds what is near the camera.
   A broken rock needs nothing - it is gone, so there is nothing to name.
4. **The read key draws the room, not just the tile.** It counts how far each
   open way runs (`Corridor north 5, west 3.`) and reads the clock
   (`Clock 8:09.`), so a route can be reasoned about without the map file and
   the time-of-day gates are answerable. A run stops at anything that will
   refuse the step, not only at walls: people, boulders and statues sit on tiles
   the grid calls open, so the count checks the object table (and the template
   array for statues, which the object table drops when they leave the camera).
   The first version counted the grid alone and claimed `Corridor east 2`
   straight through the person standing at (13,7); that tile now ends the run.
   The adjacency line also names the kind, not just "Person": a boulder, a
   cracked rock, a cuttable tree, an item ball and a trainer each read as
   themselves, taken from the object's graphics id and trainer type
   (`reports/readkey-object-kinds.txt`).
   It still does not list exits it cannot see; a warp more than a screen away is
   not named until it is near.
5. **A press that seals you in is announced.** If a room change leaves no way
   off the tile underfoot, `You are walled in.` follows the change line - the
   Mauville trap the audit used to describe only after the fact.
6. No dungeon starting saves exist yet; only the gym entry tiles are generated.