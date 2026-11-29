"""Walk a Trick House puzzle room to the Trick Master's scroll and read it.

Every room's own script completes the same way: the scroll is a sign event, and
`Route110_TrickHousePuzzleN_EventScript_FoundScroll` sets
`VAR_TRICK_HOUSE_PUZZLE_N_STATE` to 1 the first time it is read. That variable is
the observable success signal - the room's door opens from it - so this driver
walks to the scroll, presses A on it, and then reads the variable back through
the dev port instead of guessing from the room's shape.

Rooms 2, 3 and 7 are built on warp tiles the collision grid cannot see, so every
step is checked against the tile it was supposed to land on; a mismatch is
recorded as a warp and the walk re-plans from where it actually is.

    python3 artifacts/playtest/trick_rooms.py --puzzle 5
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from maps import DIRS, Grid  # noqa: E402
from pad import Pad  # noqa: E402

GROUP = 29
ENTRANCE = (0, 21)
REPORT = os.path.join(HERE, "reports", "trick-house-sweep.txt")

# sign event tiles, from each room's map.json
SCROLL = {2: (14, 14), 3: (0, 14), 5: (11, 21), 6: (0, 10), 7: (6, 17), 8: (3, 21)}
# VAR_TRICK_HOUSE_PUZZLE_N_STATE (constants/vars.h): 1 once the scroll is read
STATE = {2: 0x40AC, 3: 0x40AD, 5: 0x40AF, 6: 0x40B0, 7: 0x40B1, 8: 0x40B2}
# Tiles whose coord-event script changes the room. In puzzle 2 every button
# shutters a door (`setmetatile ... Door_Shuttered`), so the route has to miss
# them; the four button tiles are its coord_events in map.json.
AVOID = {2: [(11, 12), (0, 4), (14, 5), (7, 11)]}
# (0,21) and (1,21) are the room's own ways back out to the Trick House
# entrance hall (`warp_events`), so a route that crosses them leaves the room.
WARPS_OUT = [(0, 21), (1, 21)]


def tile(p):
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def say(*a):
    print(*a, flush=True)


def drain(p, tag, keep=None):
    for fr, text in p.words():
        if keep and keep not in text:
            continue
        say(f"  [{tag} f{fr}] {text}")


def clear_battle(p, limit=90):
    """Fight with ordinary A presses; A on a switch prompt opens the party
    screen, so back out of any menu rather than pressing A inside it."""
    n = 0
    while n < limit:
        s = p.scene()
        if s == "overworld":
            break
        if s in ("party", "menu", "summary", "bag"):
            p.cancel(20)
            p.frames(150)
        else:
            p.confirm(55)
            p.frames(165)
        n += 1
    return n


def face_and_read(p, scroll, tile_now):
    """Face the scroll from the tile beside it and press A on it."""
    dx = scroll[0] - tile_now[0]
    dy = scroll[1] - tile_now[1]
    if dx == 0 and dy == 0:
        # Standing on the sign tile is not how signs are read; step off first.
        return False
    d = ("right" if dx > 0 else "left") if dx else ("down" if dy > 0 else "up")
    for _ in range(3):
        p.action(d, 50)
        p.frames(150)
    for _ in range(3):
        p.confirm(85)
        p.frames(320)
        drain(p, "scroll")
        if p.scene() != "overworld":
            clear_battle(p)
        # The scroll's own text is the only proof; stop on anything substantial.
        text = " ".join(t for _, t in p.words())
        if "TRICK" in text.upper() or "SCROLL" in text.upper() or "MASTER" in text.upper():
            break
    return True


def walk(p, puzzle, grid):
    scroll = SCROLL[puzzle]
    goals = [(scroll[0] + dx, scroll[1] + dy)
             for dx, dy in ((0, 1), (0, -1), (-1, 0), (1, 0))]
    log = []
    tile_now = tile(p)
    blocked = set(AVOID.get(puzzle, ())) | set(WARPS_OUT)
    warps = []
    steps = 0
    for _ in range(150):
        if p.scene() != "overworld":
            # A trainer's line in a corridor is a real battle; fight it with
            # ordinary A presses and pick the walk up where the game puts us.
            n = clear_battle(p, limit=80)
            p.frames(220)
            log.append(("battle", n, tile(p)))
            tile_now = tile(p)
            continue
        if tile_now in goals:
            return {"tile": tile_now, "steps": steps, "warps": warps, "log": log, "at": True}
        # A tile that has already thrown the walk somewhere else (an arrow warp
        # going the wrong way up the room's escalator) is avoided from then on,
        # which is what makes the walker take the room's real route instead of
        # looping over the same lift.
        avoid = (blocked | set(want for want, _ in warps)) - {tile_now}
        best = None
        for goal in goals:
            path = grid.path(tile_now, goal, blocked=avoid - {goal})
            if path and (best is None or len(path) < len(best[1])):
                best = (goal, path)
        if best is None:
            log.append(("no route", tile_now, sorted(blocked)[:8]))
            return {"tile": tile_now, "steps": steps, "warps": warps, "log": log, "at": False}
        goal, path = best
        d = path[0]
        dx, dy = DIRS[d]
        want = (tile_now[0] + dx, tile_now[1] + dy)
        moved, o = p.step(d, settle=110)
        steps += 1
        landed = (o["x"] - 7, o["y"] - 7)
        if p.scene() != "overworld":
            clear_battle(p)
            p.frames(200)
            landed = tile(p)
        if not moved:
            drain(p, f"{d}{steps}")
            # A refused step is the room's own obstacle: a rock that wants
            # ROCK SMASH, a doll's quiz, a shuttered door. Answer whatever box
            # the press opens (YES is the first option everywhere here), then
            # try the same step again.
            for _ in range(4):
                p.confirm(70)
                p.frames(230)
                drain(p, f"{d}{steps}-ans")
                if p.scene() not in ("overworld", "battle"):
                    continue
                break
            # The break's own message holds the field for a moment; give it
            # room and one more press before calling the tile blocked.
            p.frames(320)
            p.confirm(80)
            p.frames(320)
            moved, o = p.step(d, settle=110)
            landed = (o["x"] - 7, o["y"] - 7)
            if not moved:
                blocked.add(want)
                log.append(("blocked", want))
                tile_now = tile(p)
                continue
        if landed != want:
            warps.append((want, landed))
            log.append(("warp", want, landed))
        tile_now = landed
    return {"tile": tile_now, "steps": steps, "warps": warps, "log": log, "at": False}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    args = ap.parse_args()
    n = args.puzzle
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    before = p.ask(cmd="emerald_dev_var", id=STATE[n])
    say(f"puzzle {n}: VAR before = {before}")
    p.force_map(GROUP, 2 + n, ENTRANCE[0], ENTRANCE[1])
    p.ask(cmd="emerald_dev_free")
    p.frames(230)
    clear_battle(p)
    say("at", tile(p), "scene", p.scene())
    drain(p, "in", keep="Trick House")
    grid = Grid(f"LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE{n}")
    res = walk(p, n, grid)
    say("walk ended at", res["tile"], "steps", res["steps"], "warps", res["warps"], "adjacent", res["at"])
    for entry in res["log"][-6:]:
        say("  log", entry)
    if res["at"]:
        face_and_read(p, SCROLL[n], res["tile"])
    after = p.ask(cmd="emerald_dev_var", id=STATE[n])
    say(f"puzzle {n}: VAR after = {after}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
