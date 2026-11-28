"""Search Sootopolis's ice floor for a run that opens the first staircase.

The floor's rule, from src/field_tasks.c: thin ice counts +1 for every tile the
player crosses, cracked ice (what a crossed tile becomes) resets the counter to 0
and breaks under the player, and step arrows force a direction. The map unlocks
the first staircase at exactly 8 (`SootopolisCity_Gym_1F_OnFrame`), so a route
that crosses eight fresh thin-ice tiles in one visit opens it.

This simulates that from the map's own metatile behaviors and prints the pad
directions, so the harness walks a route that cannot be a guess.
"""

import sys

sys.path.insert(0, "artifacts/playtest")

import mapdata  # noqa: E402

MAP = "SootopolisCity_Gym_1F"
LAYOUT = "SootopolisCity_Gym_1F_Layout"
START = (8, 20)
DIRS = {"north": (0, -1), "south": (0, 1), "east": (1, 0), "west": (-1, 0)}


def behaviours():
    hdr = open("third_party/pokeemerald/include/constants/metatile_behaviors.h").read()
    body = hdr.split("enum {", 1)[1].split("};", 1)[0]
    val, names = -1, {}
    for line in body.splitlines():
        line = line.split("//")[0].strip().rstrip(",")
        if not line:
            continue
        if "=" in line:
            name, n = line.split("=", 1)
            val = int(n.strip(), 0)
        else:
            name, val = line, val + 1
        names.setdefault(name.strip(), val)
    return names


NAMES = behaviours()
THIN = NAMES["MB_THIN_ICE"]
CRACKED = NAMES["MB_CRACKED_ICE"]
ICE = NAMES["MB_ICE"]
ARROWS = {NAMES["MB_SLIDE_EAST"]: "east", NAMES["MB_SLIDE_WEST"]: "west",
          NAMES["MB_SLIDE_NORTH"]: "north", NAMES["MB_SLIDE_SOUTH"]: "south"}
LAY = mapdata.Layout(LAYOUT)


def beh(t):
    return LAY.behavior(*t)


def is_ice(t):
    return t[0] >= 0 and t[1] >= 0 and t[0] < LAY.width and t[1] < LAY.height and \
        beh(t) in (THIN, CRACKED, ICE)


def walkable(t):
    return t[0] >= 0 and t[1] >= 0 and t[0] < LAY.width and t[1] < LAY.height and \
        LAY.walkable(*t)


def slide(pos, d, visited):
    """Follow a step onto ice: returns (end, visited, count_delta, fell)."""
    dx, dy = DIRS[d]
    cur = pos
    delta = 0
    guard = 0
    while True:
        guard += 1
        if guard > 60:
            return cur, visited, delta, True
        nxt = (cur[0] + dx, cur[1] + dy)
        if not walkable(nxt):
            return cur, visited, delta, False
        if beh(nxt) in ARROWS:
            d = ARROWS[beh(nxt)]
            dx, dy = DIRS[d]
            cur = nxt
            continue
        if beh(nxt) == CRACKED:
            return nxt, visited, 0, True          # breaks: counter resets
        if not is_ice(nxt):
            return cur, visited, delta, False     # slid up onto the floor
        if nxt in visited:
            return nxt, visited, 0, True          # cracked on the way: reset
        visited = visited | {nxt}
        delta += 1
        cur = nxt


def search(start, need=8, depth=26):
    best = (0, [])
    stack = [(start, frozenset(), 0, [])]
    while stack:
        pos, visited, count, path = stack.pop()
        if count >= need:
            return count, path
        if len(path) >= depth:
            continue
        if count > best[0]:
            best = (count, path)
        for d in DIRS:
            end, vis, delta, fell = slide(pos, d, visited)
            if fell or delta == 0 or end == pos:
                continue
            stack.append((end, vis, count + delta, path + [d]))
    return best


def main():
    count, path = search(START)
    print("best count", count, "in", len(path), "moves")
    pos = START
    visited = frozenset()
    for d in path:
        end, visited, delta, fell = slide(pos, d, visited)
        print("  %-5s %s -> %s  +%d %s" % (d, pos, end, delta, "FELL" if fell else ""))
        pos = end
    print("ends at", pos)


if __name__ == "__main__":
    main()
