"""Solve Mossdeep's statue maze from the map data alone.

Why the earlier model failed
---------------------------
The statues are not turned about a centre. `MoveRotatingTileObjects`
(`src/rotating_tile_puzzle.c`) reads the metatile **under each statue**; if that
metatile is one of the five coloured arrow rows it moves the statue one tile in
the direction the arrow points, then turns it counter-clockwise to face the next
arrow. So each statue walks a loop of arrow tiles, and the switch that moves it
is the *colour of the tile it is standing on* - not a global quarter turn.

The rows are `METATILE_MossdeepGym_YellowArrow_Right` (0x250) onward, one row of
`METATILE_ROW_WIDTH` (8) metatiles per colour: yellow, blue, green, purple, red.
Within a row, 0..3 are the arrows right/down/left/up.

A switch also fires by being **stepped on**, not by a button press, so entering a
switch tile is itself a press. That is the second thing the old planner missed:
its routes walked over switches without simulating the statues they moved.

This module builds the exact state machine - `(player tile, statue tiles)` - and
searches it. It needs no emulator and no measurement.

    python3 artifacts/playtest/mossdeep_arrows.py            # sanity + route
    python3 artifacts/playtest/mossdeep_arrows.py --json     # route as JSON
"""

import argparse
import json
import os
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from maps import Grid, DIRS  # noqa: E402

ROOT = os.path.join(HERE, "..", "..", "third_party", "pokeemerald")
MAP = os.path.join(ROOT, "data", "maps", "MossdeepCity_Gym", "map.json")

ARROW_START = 0x250          # METATILE_MossdeepGym_YellowArrow_Right
ROW_WIDTH = 8                # METATILE_ROW_WIDTH
COLOURS = ["yellow", "blue", "green", "purple", "red"]
ARROWS = {0: "east", 1: "south", 2: "west", 3: "north"}
STEPS = {"east": (1, 0), "south": (0, 1), "west": (-1, 0), "north": (0, -1)}

ENTRANCE = (6, 35)
GOAL = (23, 8)               # the tile below Tate and Liza


def load_map():
    with open(MAP) as fh:
        return json.load(fh)


def arrow_at(grid, tile):
    """(colour, direction) for an arrow metatile, else None."""
    metatile = grid.metatile(*tile)
    if metatile is None:
        return None
    rel = metatile - ARROW_START
    if rel < 0 or rel >= len(COLOURS) * ROW_WIDTH:
        return None
    colour, num = divmod(rel, ROW_WIDTH)
    if num not in ARROWS:
        return None
    return colour, ARROWS[num]


def statues(data):
    return {(o["x"], o["y"]) for o in data["object_events"]
            if "STATUE" in o["graphics_id"]}


def switches(data):
    """Switch tile -> colour, read from the coord event's script name."""
    table = {}
    named = {
        "YellowFloorSwitch": 0, "BlueFloorSwitch": 1, "GreenFloorSwitch": 2,
        "PurpleFloorSwitch": 3, "RedFloorSwitch": 4,
    }
    for event in data["coord_events"]:
        script = event.get("script", "")
        for name, colour in named.items():
            if name in script:
                table[(event["x"], event["y"])] = colour
    return table


def warps(data):
    """Warp tile -> landing tile, resolved through dest_warp_id."""
    events = data["warp_events"]
    out = {}
    for i, event in enumerate(events):
        if event.get("dest_map") != "MAP_MOSSDEEP_CITY_GYM":
            continue
        target = int(event["dest_warp_id"])
        if target < len(events):
            out[(event["x"], event["y"])] = (events[target]["x"], events[target]["y"])
    return out


def static_blocked(grid, data):
    """Impassable tiles plus every object event that never moves (people).

    Arrows are NOT walls: stepping east from (24,23) onto the up arrow at
    (25,23) works in the build. The one refusal seen there came from something
    that is not in the map data at all - a person wandering into the lane - so
    the live people list is what the walker feeds in.
    """
    blocked = set()
    for y in range(grid.h):
        for x in range(grid.w):
            if not grid.passable(x, y):
                blocked.add((x, y))
    for o in data["object_events"]:
        if "STATUE" not in o["graphics_id"]:
            blocked.add((o["x"], o["y"]))
    return blocked


def pressed(pos_of_statues, colour, grid):
    """Statues on a tile of this colour step one tile along their arrow."""
    out = []
    for tile in pos_of_statues:
        arrow = arrow_at(grid, tile)
        if arrow is None or arrow[0] != colour:
            out.append(tile)
            continue
        dx, dy = STEPS[arrow[1]]
        nxt = (tile[0] + dx, tile[1] + dy)
        out.append(nxt)
    return tuple(sorted(out))


def in_bounds(grid, tile):
    """The map is finite; the grid happily answers outside it, and a route that
    leaves the gym is not a route through it."""
    return 0 <= tile[0] < grid.w and 0 <= tile[1] < grid.h


def solve(grid, data, start=ENTRANCE, goal=GOAL, stones=None, extra_blocked=()):
    if stones is None:
        stones = statues(data)
    stones = tuple(sorted(stones))
    switch_at = switches(data)
    warp_at = warps(data)
    blocked = static_blocked(grid, data) | set(extra_blocked)

    start_state = (start, stones)
    seen = {start_state}
    queue = deque([(start_state, [])])
    while queue:
        (pos, stone_tiles), route = queue.popleft()
        if pos == goal:
            return route
        occupied = set(stone_tiles) - {pos}
        # Stepping onto a switch tile fires it: that is a press in the same move.
        for direction, (dx, dy) in DIRS.items():
            nxt = (pos[0] + dx, pos[1] + dy)
            if not in_bounds(grid, nxt) or nxt in blocked or nxt in occupied:
                continue
            if nxt in warp_at:
                land = warp_at[nxt]
                if land in occupied:
                    continue
                state = (land, pressed(stone_tiles, switch_at[land], grid)
                         if land in switch_at else stone_tiles)
                step = {"op": "warp", "from": nxt, "to": land}
            else:
                state = (nxt, pressed(stone_tiles, switch_at[nxt], grid)
                         if nxt in switch_at else stone_tiles)
                step = {"op": "walk", "dir": direction, "to": nxt}
            if state in seen:
                continue
            seen.add(state)
            queue.append((state, route + [step]))
    return None


def describe(grid, data):
    lines = []
    stones = sorted(statues(data))
    on_arrows = [(t, arrow_at(grid, t)) for t in stones]
    lines.append("statues: %d, on an arrow: %d" %
                 (len(stones), sum(1 for _, a in on_arrows if a)))
    for tile, arrow in on_arrows:
        if arrow:
            lines.append("  %s on %s arrow pointing %s" % (tile, COLOURS[arrow[0]], arrow[1]))
    for tile, colour in sorted(switches(data).items()):
        lines.append("switch %s -> %s" % (tile, COLOURS[colour]))
    for tile, land in sorted(warps(data).items()):
        lines.append("panel %s -> %s" % (tile, land))
    return lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--describe", action="store_true")
    args = ap.parse_args()

    grid = Grid("LAYOUT_MOSSDEEP_CITY_GYM")
    data = load_map()

    if args.describe:
        print("\n".join(describe(grid, data)))
        return

    route = solve(grid, data)
    if args.json:
        print(json.dumps(route or [], indent=1))
        return
    print("\n".join(describe(grid, data)))
    if route is None:
        print("no route found")
        return
    print("route: %d steps" % len(route))
    for step in route:
        print("  %s" % (step,))


if __name__ == "__main__":
    main()
