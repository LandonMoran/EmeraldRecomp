"""Learn a Trick House room's walkable graph from observed pad steps, then use it.

The static layout has been wrong about a few tiles in every room this project has
tried (puzzle 2's (10,20), puzzle 7's (9,19), puzzle 3's (3,14) all refuse a step
while the layout calls them walkable and no object stands there), so the running
game is the only authority used here. Each attempted pad step records exactly one
of three outcomes for `(tile, direction)`:

    ("move", tile)   the step landed on the adjacent tile
    ("warp", tile)   the step landed somewhere else (a pad, panel or escalator)
    ("blocked", None) the step was refused

Exploration is frontier search over that observed graph, guided by distance to the
scroll's neighbours, so it never plans through a tile the game has not actually
allowed. Any battle, script or warp ends the probe for that step and the walker
re-reads the player's tile before recording anything, so the map cannot go stale
silently.

    python3 artifacts/playtest/trick_learn.py --puzzle 7
"""

import argparse
import os
import re
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import trick_plan as tp  # noqa: E402
from maps import DIRS  # noqa: E402
from pad import Pad  # noqa: E402

REPORT = os.path.join(HERE, "reports", "trick-house-sweep.txt")
ENTRANCE = (0, 21)


def tile(p):
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def say(*a):
    print(*a, flush=True)


def drain(p, tag):
    for fr, text in p.words():
        say(f"  [{tag} f{fr}] {text}")


def settle(p, limit=90):
    n = 0
    while n < limit and p.scene() != "overworld":
        if p.scene() in ("party", "menu", "summary", "bag"):
            p.cancel(20)
            p.frames(150)
        else:
            p.confirm(55)
            p.frames(165)
        n += 1
    p.frames(120)
    return n


def heuristic(t, goals):
    return min(abs(t[0] - g[0]) + abs(t[1] - g[1]) for g in goals)


def first_known_step(edges, cur, goals):
    """BFS over observed edges to the nearest tile with an untried direction."""
    seen = {cur}
    q = deque([(cur, [])])
    while q:
        node, path = q.popleft()
        untried = [d for d in DIRS if (node, d) not in edges]
        if untried and node != cur:
            return path
        for d, out in edges.items():
            if d[0] != node or out[0] == "blocked":
                continue
            nxt = out[1]
            if nxt in seen:
                continue
            seen.add(nxt)
            q.append((nxt, path + [(d, nxt)]))
    return None


def explore(p, puzzle, max_steps=240, verbose=True):
    scroll = tp.SCROLL[puzzle]
    goals = {(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()}
    edges = {}
    cur = tile(p)
    room_name = p.map_name()
    steps = 0
    warps = []
    while steps < max_steps:
        if cur in goals:
            return cur, edges, steps, warps, True
        d = want = None
        # (0,21) and (1,21) are the room's own back door to the entrance hall;
        # stepping on them leaves the room, so they are never probed.
        untried = [dd for dd in DIRS if (cur, dd) not in edges
                   and (cur[0] + DIRS[dd][0], cur[1] + DIRS[dd][1]) not in tp.EXITS]
        if untried:
            d = min(untried, key=lambda dd: heuristic(
                (cur[0] + DIRS[dd][0], cur[1] + DIRS[dd][1]), goals))
            want = (cur[0] + DIRS[d][0], cur[1] + DIRS[d][1])
        else:
            path = first_known_step(edges, cur, goals)
            if not path:
                return cur, edges, steps, warps, False
            for d, want in path:
                moved, o = p.step(d, settle=80)
                steps += 1
                landed = (o["x"] - 7, o["y"] - 7)
                if p.scene() != "overworld":
                    settle(p)
                    landed = tile(p)
                if moved and landed != want:
                    warps.append((want, landed))
                cur = landed
                if cur in goals:
                    return cur, edges, steps, warps, True
            continue
        moved, o = p.step(d, settle=80)
        steps += 1
        landed = (o["x"] - 7, o["y"] - 7)
        if p.scene() != "overworld":
            # a battle, a menu or a script took the step: re-observe, record nothing
            settle(p)
            landed = tile(p)
            if landed != cur:
                warps.append((cur, landed))
            cur = landed
            continue
        if not moved:
            # a refused step is the room talking: answer it, then try once more
            p.confirm(70)
            p.frames(240)
            if p.scene() != "overworld":
                settle(p)
                cur = tile(p)
                continue
            moved, o = p.step(d, settle=80)
            steps += 1
            landed = (o["x"] - 7, o["y"] - 7)
        if p.map_name() != room_name:
            say(f"  left the room: {p.map_name()}")
            return cur, edges, steps, warps, False
        if moved:
            kind = "move" if landed == want else "warp"
            edges[(cur, d)] = (kind, landed)
            if kind == "warp":
                warps.append((want, landed))
            cur = landed
        else:
            edges[(cur, d)] = ("blocked", None)
        if verbose and steps % 20 == 0:
            say(f"  .. {steps} steps, at {cur}, {len(edges)} edges known")
    return cur, edges, steps, warps, False


def read_scroll(p, puzzle):
    scroll = tp.SCROLL[puzzle]
    here = tile(p)
    dx, dy = scroll[0] - here[0], scroll[1] - here[1]
    d = ("right" if dx > 0 else "left") if dx else ("down" if dy > 0 else "up")
    for _ in range(2):
        p.action(d, 50)
        p.frames(150)
    for _ in range(4):
        p.confirm(85)
        p.frames(340)
        drain(p, "scroll")
        if p.scene() != "overworld":
            settle(p)
    return p.ask(cmd="emerald_dev_var", id=tp.STATE[puzzle])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    ap.add_argument("--max-steps", type=int, default=240)
    args = ap.parse_args()
    n = args.puzzle
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    before = p.ask(cmd="emerald_dev_var", id=tp.STATE[n])
    say(f"puzzle {n}: VAR before {before}")
    p.force_map(29, 2 + n, ENTRANCE[0], ENTRANCE[1])
    p.ask(cmd="emerald_dev_free")
    p.frames(240)
    settle(p)
    drain(p, "in")
    end, edges, steps, warps, at = explore(p, n, args.max_steps)
    say(f"explored {steps} steps, {len(edges)} edges, at {end}, at-scroll {at}")
    if warps:
        say("  warps seen:", warps[-6:])
    if at:
        say(f"VAR after {read_scroll(p, n)}")
    else:
        say(f"VAR after {p.ask(cmd='emerald_dev_var', id=tp.STATE[n])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
