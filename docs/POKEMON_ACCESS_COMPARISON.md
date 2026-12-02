# Pokémon Access vs this layer: what they do better

Nuive's [pokemon-access](https://github.com/nuive/pokemon-access) is the
reference implementation for playing these games by ear. This is a module-by-
module comparison, written after reading their GBA scripts in full — not from
memory of what the project is "about". The point is to name the places where
they are better, so those can be fixed here.

Read for this review: `gba.lua` (2,770 lines), `pokemon.lua` (1,063),
`gb.lua` (719), `a-star.lua`, `message.lua`, `encoding.lua`, `serpent.lua`,
`crc32.lua`, `win-controls.lua`, and `game/emerald/en/{memory,maps,sprites,
chars}.lua`.

## The architectural difference that shapes everything

They run inside VBA-ReRecording as Lua, read the emulator's memory and video
RAM, speak through Tolk/NVDA (`Tolk_Output(text, interrupt=false)`), and play
sounds through the emulator's `audio.play(path, loop, pan, volume)`.

We run inside the recompiled game, hook the engine's own text printer, read
guest memory directly, speak through Android TTS, and play cues through
`SoundPool`.

That difference decides several of the comparisons below in their favour, and
several in ours. It is not a matter of effort.

## Where they are better

### 1. Reading is on demand, so speech never lags

Their text reader (`read_text`, `output_lines`, `read_textbox`) is called when
the player asks. Ours speaks every string the game prints, which is strictly
more information per second — and that was the bug: a conversation built a
queue the player heard several presses behind.

**Fixed this pass.** Every pad press now stops the voice and clears the queue
before acting. That is a port of their behaviour (on-demand reading) into a
push-based layer, and it is the largest single usability difference we had.

### 2. A scan you can walk to: `read_current_item` / `pathfind` / `speak_path`

Their loop is: a key cycles the landmarks on the map (`get_warps`,
`get_signposts`, `get_objects` → `filter_list` → `read_current_item`), each one
is announced with a compass direction, and `pathfind` computes a route to the
currently selected one (`find_path_to` → `a_star` with `valid_path`, which
consults collision, ledges and HMs) and `speak_path` reads the route back as
turns.

We have the planner — `emerald_touch_field.cpp` plans with elevation, warps,
ledges and surfing, better than their `valid_path` — but it is only reachable
by tap or by the TCP harness. **The spoken layer has no "walk me there".**
That is the single largest functional gap left, and closing it needs a new
bound (the read/repeat/stop binds are taken) plus plumbing into the touch
planner. Not done in this pass.

### 3. Whole-room enumeration

`get_warps()` returns every warp on the map, and the item cycle treats them as
a list. We announced only the nearest door while walking.

**Ported this pass:** a new `nav_exits_line` names every exit, nearest first,
de-duplicated by direction — spoken on arrival ("New area. Slateport City.
Exits north 4, east 7.") and in the read key.

### 4. Object naming by sprite

Their `sprites.lua` names every field sprite; we said "Person" for everything
that was not a boulder, rock, tree or item.

**Ported:** `emerald_sprites.cpp`, keyed by the decomp's `OBJ_EVENT_GFX_*`
ids — "Nurse west", "Bug catcher south", 52 kinds.

### 5. Cue set breadth

Their `sounds/` covers surfaces, doors, stairs, gates, boulders, holes,
waterfalls, ice cracking, switches and a menu indicator. We had seven invented
cues.

**Not ported, deliberately.** Their files are captures of the game's own sound
effects and the upstream repository carries no licence; this project ships its
own cue set instead (`docs/a11y-sfx.md`). The cue table was also kept as it is
because the menu and battle cues it once had were removed on purpose: Emerald
already sounds those, and a second sound over the top is noise. The trigger
work for terrain hazards (cracked ice, thin ice, waterfalls, pits) remains open
and would need recordings of our own.

### 6. Renaming maps

`rename_map` / `get_custom_name` let a player give a map their own name (a room
they always get lost in). We have only the compiled name table. Not ported: it
needs storage, a naming flow and a launcher setting.

### 7. Inspecting beyond the player

Their virtual camera (`camera_move`, `read_tiles`, `check_coordinates_on_screen`)
lets a blind player explore the screen without moving. We read the live object
board and the map header directly, so a camera would add nothing: our data is
not limited to what is drawn. No port needed.

## Where we are better

| Concern | Theirs | Ours |
| --- | --- | --- |
| Text | Scrapes the window buffer and decodes tiles | Hooks the engine's text printer: exact strings, before the typewriter |
| Battle | Reads HP from RAM | Same, plus move list, PP, targets, bag use, party structures |
| Menus | Per-menu readers (`read_menu_item`, `read_battle_move_menu_item`, `read_deposit_box`, …) | One cursor model over the engine's scene state, plus the printer for labels |
| Pathfinding | A\* on walkability, HMs | A\* with elevation, ledges, warps, surfing, replanning (`emerald_touch_field.cpp`) |
| Cues | Direct `audio.play`, no rate limiting | Per-cue cooldowns, global gap, priorities, stereo pan, fallback tones |
| Cue + speech | Both, by hand at each site | Both from one `play_cue(cue, say, pan)` call, with refusal/retry semantics |
| Layout knowledge | Reading scripted map metadata at run time | Compiled map names, gym/Trick House knowledge, terrain classes from metatile behaviour |
| Story surfaces | Generic | Audited end-to-end: eight gyms, PC, shop, bag, save, fishing, contests |

Their screen scraping is the weaker foundation: it needs the text to be drawn
in a known font, and it breaks when a menu is drawn differently. Hooking the
printer removes that class of failure entirely.

## Verdict by their module

| Their module | Verdict |
| --- | --- |
| `read_text` / `read_textbox` / `output_lines` | Ours better (printer hook). Their on-demand model ported as flush-on-press |
| `read_menu_item`, `read_list_menu_item`, battle/target/deposit readers | Ours covers the same surfaces; ours reads structures, theirs reads pixels |
| `get_warps`, `get_signposts`, `get_objects`, `get_connections` | Theirs better as a *list*. Ported the warp listing; signpost/object lists not yet |
| `read_current_item` / `pathfind` / `speak_path` | Theirs better. Not ported (needs a bind + planner plumbing) |
| `find_path_to_xy`, `valid_path`, `a-star.lua` | Ours better (elevation, ledges, warps, surfing) |
| `camera_move` family | Not applicable (no viewport) |
| `sprite` table (`sprites.lua`) | Theirs better. Ported |
| Sound set | Theirs broader; deliberately not imported (see §5) |
| `memory.lua` addresses | Equivalent; ours are richer (PC, party, battle, save block) |
| `maps.lua` names | Equivalent; ours is compiled from decomp metadata, theirs is a table |
| `chars.lua` decoding | Equivalent; ours decodes from the ROM's own tables |
| `rename_map`, `write_names` | Theirs only. Not ported |
| `gb.lua` (Game Boy) | Different platform; nothing to take for a GBA game |
| `serpent.lua`, `crc32.lua`, `encoding.lua` | Serialisation and FFI helpers, no equivalent need here |
| `win-controls.lua` | Window focus helpers for the emulator; not applicable |

## Left undone, deliberately

1. **Walk-to-current-landmark and route reading.** The most valuable remaining
   gap. Needs a dedicated bind (launcher row + Mods menu per repo rules) and a
   path from the spoken layer into `emerald_touch_field`'s planner.
2. **Landmark cycling** (their `NextItem`/`PrevItem`/filter). Same binding
   problem; the exits line covers the most common question in the meantime.
3. **Map renaming.** Storage and a naming flow.
4. **Gate cues** (`s_rotating_door`). The Trick House gate already speaks its
   state; a cue per gate state is the next refinement.

Nothing in the list above is blocked by a technical unknown; each is a scope
decision, written down so it can be picked up rather than rediscovered.
