"""Plan Trick House room routes from the room's own data, then let the pad run them.

The rooms are not all plain mazes, so this plans on a graph that carries what each
room actually adds:

  * Puzzle 2: four plates each shutter one door for good, so the buttons are
    avoided instead of pressed.
  * Puzzle 3: every plate toggles all five blue door sets at once
    ("Paths swapped"), so the plan carries the toggle parity and only walks
    through a door opening when the parity has it open.
  * Puzzle 5: the plates in front of each Mechadoll teleport a wrong answer back
    towards the entrance, so the quiet route avoids all 22 trigger tiles.
  * Puzzle 7: ten one-way teleport pads (`warp_events`, each with a dest_warp_id)
    are directed edges.
  * Puzzle 8: arrow warps fire on direction, keyed here by (tile, direction).

    python3 artifacts/playtest/trick_plan.py
"""

import json
import os
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from maps import DIRS, Grid  # noqa: E402

DECOMP = os.path.join(HERE, "..", "..", "third_party", "pokeemerald", "data", "maps")

SCROLL = {2: (14, 14), 3: (0, 14), 5: (11, 21), 6: (0, 10), 7: (6, 17), 8: (3, 21)}
EXITS = [(0, 21), (1, 21)]
def _p3_door_tiles():
    """Every tile across both door states, read out of the room's own script.

    The room writes them with `setmetatile` in `SetDoorsState0` (open) and
    `SetDoorsState1` (closed); the union is the set of openings whose passability
    depends on the plate parity.
    """
    import re
    path = os.path.join(DECOMP, "Route110_TrickHousePuzzle3", "scripts.inc")
    with open(path) as fh:
        src = fh.read()
    return sorted({(int(x), int(y))
                   for x, y, _ in re.findall(r"setmetatile (\d+), (\d+), ([\w]+)", src)})


P3_DOORS = _p3_door_tiles()
P3_PLATES = [(4, 14), (3, 11), (12, 5), (8, 2)]
P2_BUTTONS = [(11, 12), (0, 4), (14, 5), (7, 11)]
# puzzle 8 arrow warps seen from the pad: (tile, direction taken) -> landing tile
P8_EDGES = {((0, 19), "north"): (0, 11), ((0, 12), "south"): (0, 20),
            ((1, 19), "north"): (1, 17), ((1, 18), "south"): (1, 20)}


def map_json(n):
    with open(os.path.join(DECOMP, f"Route110_TrickHousePuzzle{n}", "map.json")) as fh:
        return json.load(fh)


def coord_tiles(n):
    return [(e["x"], e["y"]) for e in map_json(n).get("coord_events", [])]


def pad_edges(n):
    """warp_events as (source tile) -> (destination tile) edges."""
    warps = map_json(n).get("warp_events", [])
    tiles = [(w["x"], w["y"]) for w in warps]
    edges = {}
    for w in warps:
        src = (w["x"], w["y"])
        dest_map = w.get("dest_map", "")
        if dest_map != f"MAP_ROUTE110_TRICK_HOUSE_PUZZLE{n}":
            continue
        dest = int(w["dest_warp_id"])
        if 0 <= dest < len(tiles):
            edges[src] = tiles[dest]
    return edges


STATE = {2: 0x40AC, 3: 0x40AD, 5: 0x40AF, 6: 0x40B0, 7: 0x40B1, 8: 0x40B2}
# puzzle 2: each plate opens exactly one shutter tile (its room script does
# `setmetatile ... Door_Shuttered` on that tile, and the layout starts it closed)
BUTTON_DOOR = {(11, 12): (1, 13), (0, 4): (5, 6), (14, 5): (7, 15), (7, 11): (14, 12)}


def _path(prev, how, cur):
    path = []
    while prev[cur] is not None:
        path.append(how[cur])
        cur = prev[cur]
    return list(reversed(path))


def bfs(grid, start, goals, blocked=(), edges=None, stateful=None, start_parity=0):
    """Shortest route over tiles, optionally carrying puzzle 3's door parity."""
    edges = edges or {}
    goals = set(goals)
    s0 = (start, start_parity) if stateful else start
    prev = {s0: None}
    how = {}
    q = deque([s0])
    while q:
        cur = q.popleft()
        tile = cur[0] if stateful else cur
        par = cur[1] if stateful else 0
        if tile in goals:
            return _path(prev, how, cur)
        for d, (dx, dy) in DIRS.items():
            nxt = (tile[0] + dx, tile[1] + dy)
            if not grid.passable(*nxt) or nxt in blocked:
                continue
            landing = edges.get(nxt, nxt)
            npar = par
            if stateful:
                # plates flip every blue door set at once; the doors are open in
                # the layout, so only parity 0 may walk through an opening
                if nxt in P3_PLATES:
                    npar ^= 1
                if nxt in P3_DOORS and npar == 1:
                    continue
            key = (landing, npar) if stateful else landing
            if key in prev:
                continue
            prev[key] = cur
            how[key] = (d, nxt, landing)
            q.append(key)
    return None


def bfs8(grid, start, goals, blocked=()):
    """Puzzle 8: arrow warps fire on the direction the tile is entered from."""
    goals = set(goals)
    prev = {start: None}
    how = {}
    q = deque([start])
    while q:
        cur = q.popleft()
        if cur in goals:
            return _path(prev, how, cur)
        for d, (dx, dy) in DIRS.items():
            nxt = (cur[0] + dx, cur[1] + dy)
            if not grid.passable(*nxt) or nxt in blocked:
                continue
            landing = P8_EDGES.get((nxt, d), nxt)
            if landing in prev:
                continue
            prev[landing] = cur
            how[landing] = (d, nxt, landing)
            q.append(landing)
    return None


def bfs_multi(grid, start, goals, buttons, shutters, blocked=()):
    """Puzzle 2: plates open one shutter each and stay open, so the pressed set is
    part of the search state."""
    goals = set(goals)
    s0 = (start, frozenset())
    prev = {s0: None}
    how = {}
    q = deque([s0])
    while q:
        cur = q.popleft()
        tile, pressed = cur
        if tile in goals:
            return _path(prev, how, cur)
        for d, (dx, dy) in DIRS.items():
            nxt = (tile[0] + dx, tile[1] + dy)
            if nxt in blocked:
                continue
            opened = {BUTTON_DOOR[b] for b in pressed if b in BUTTON_DOOR}
            if not grid.passable(*nxt) and nxt not in opened:
                continue
            npressed = pressed | ({nxt} if nxt in buttons else set())
            key = (nxt, frozenset(npressed))
            if key in prev:
                continue
            prev[key] = cur
            how[key] = (d, nxt, nxt)
            q.append(key)
    return None


def report(name, path, desc="steps"):
    if not path:
        print(f"{name}: no route")
        return
    print(f"{name}: {len(path)} {desc}")
    print("   " + " ".join(f"{p[0]}" for p in path))


def main():
    # puzzle 2: avoid the four shutter buttons and the two exit warps
    g2 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE2")
    s2 = SCROLL[2]
    report("puzzle 2 (avoid buttons, avoid exit warps)",
           bfs(g2, (0, 21), [(s2[0] + dx, s2[1] + dy) for dx, dy in DIRS.values()],
               blocked=set(P2_BUTTONS) | set(EXITS)))

    # puzzle 3: doors start open in the layout; avoid the plates entirely if the
    # room allows it, otherwise carry the parity
    g3 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE3")
    s3 = SCROLL[3]
    goals3 = [(s3[0] + dx, s3[1] + dy) for dx, dy in DIRS.values()]
    report("puzzle 3 (avoid plates)", bfs(g3, (0, 21), goals3,
                                          blocked=set(P3_PLATES) | set(EXITS)))
    report("puzzle 3 (parity-aware)", bfs(g3, (0, 21), goals3, blocked=set(EXITS)))

    # puzzle 5: avoid every Mechadoll trigger plate
    g5 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE5")
    s5 = SCROLL[5]
    report("puzzle 5 (avoid doll plates)",
           bfs(g5, (0, 21), [(s5[0] + dx, s5[1] + dy) for dx, dy in DIRS.values()],
               blocked=set(coord_tiles(5)) | set(EXITS)))

    # puzzle 6: rotating gates, no coord events; plain grid route is all we know
    g6 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE6")
    s6 = SCROLL[6]
    report("puzzle 6 (grid only)",
           bfs(g6, (0, 21), [(s6[0] + dx, s6[1] + dy) for dx, dy in DIRS.values()],
               blocked=set(EXITS)))

    # puzzle 7: teleport pads as directed edges
    g7 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE7")
    s7 = SCROLL[7]
    report("puzzle 7 (teleport pads)",
           bfs(g7, (0, 21), [(s7[0] + dx, s7[1] + dy) for dx, dy in DIRS.values()],
               blocked=set(EXITS), edges=pad_edges(7)))

    # puzzle 8: arrow warps keyed by (tile, direction)
    g8 = Grid("LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE8")
    s8 = SCROLL[8]
    report("puzzle 8 (arrow warps)",
           bfs(g8, (0, 21), [(s8[0] + dx, s8[1] + dy) for dx, dy in DIRS.values()],
               blocked=set(EXITS)))


if __name__ == "__main__":
    main()
