"""Walk Mossdeep's statue gym: plan on the model, correct only where the game says no.

Why this shape
--------------
The gym has 21 statues but the object table only holds the ones near the camera -
a live read returned 7, then 1, then 6 at different points, so a plan built from
"the statues I can see" is planning against a board that does not exist. Two
earlier attempts died on exactly that: the first executed the model open-loop and
stopped at step 31; the second replanned from the visible subset and boxed itself
into a pocket at (8,10).

So: the model (`mossdeep_arrows.py`, exact for this mechanic) owns the board, and
the game is the referee. Every step the model is advanced by the press it believes
it made; a refusal is the game contradicting it, and the refused tile is marked
solid for the rest of the walk instead of being asked again. That is how the
Trick House boulder runs are driven too.

    python3 artifacts/playtest/mossdeep_walk.py \
        --report reports/mossdeep-live.txt --goal 23,8
"""

import argparse
import sys

HERE = "artifacts/playtest"
sys.path.insert(0, HERE)

import mossdeep_arrows as ma  # noqa: E402
from gym_walker import here        # noqa: E402
from maps import Grid              # noqa: E402
from pad import Pad                # noqa: E402

GFX_STATUE = 224      # OBJ_EVENT_GFX_TRICK_HOUSE_STATUE, reused by this gym
GROUP, NUM = 14, 0    # MossdeepCity_Gym
DIRS = {"north": (0, -1), "south": (0, 1), "east": (1, 0), "west": (-1, 0)}


def seen_statues(p):
    """The statues the object table holds right now (camera-limited, for logging)."""
    return tuple(sorted((x, y) for g, x, y in p.objects(limit=64) if g == GFX_STATUE))


def people_now(p, tile):
    out = {(x, y) for g, x, y in p.objects(limit=64) if g != GFX_STATUE}
    out.discard(tile)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--goal", default="23,8", help="tile below Tate and Liza")
    ap.add_argument("--start", default="6,35", help="gym entrance")
    ap.add_argument("--report", default="artifacts/playtest/reports/mossdeep-live.txt")
    ap.add_argument("--max-steps", type=int, default=120)
    ap.add_argument("--no-prepare", action="store_true")
    args = ap.parse_args()

    goal = tuple(int(v) for v in args.goal.split(","))
    start = tuple(int(v) for v in args.start.split(","))

    grid = Grid("LAYOUT_MOSSDEEP_CITY_GYM")
    data = ma.load_map()
    switch_at = ma.switches(data)

    p = Pad(transcript=args.report)
    if not args.no_prepare:
        p.force_map(GROUP, NUM, start[0], start[1], settle=260)
        p.frames(90)
    tile = here(p)
    stones = tuple(sorted(ma.statues(data)))
    p.say("start", f"at {tile}, goal {goal}, model {len(stones)} statues")

    stuck = set()
    refusals = {}

    # One route, followed. Re-solving every frame was what put the walk into an
    # unsolvable configuration: the model stays consistent only while the switch
    # sequence is the one the route was solved with, and a fresh solve each step
    # can pick a different (also valid) route and a different sequence.
    route = ma.solve(grid, data, start=tile, stones=stones)
    if not route:
        p.say("plan", f"no route from {tile}")
        return 1
    p.say("route", f"{len(route)} steps from {tile}")

    for step_no in range(args.max_steps):
        if tile == goal:
            break
        if not route:
            p.say("plan", f"route exhausted at {tile}")
            break
        move = route[0]
        direction = move.get("dir")
        if direction is None:
            direction = next(d for d, s in DIRS.items()
                             if (tile[0] + s[0], tile[1] + s[1]) == move["from"])
        p.step(direction, settle=70)
        p.flush_speech(f"s{step_no + 1}")
        after = here(p)
        if after == tile:
            message = p.ask(cmd="emerald_a11y_status").get("message") or ""
            p.say("refused", f"{direction} from {tile} ({message}); visible {len(seen_statues(p))}")
            key = (tile, direction)
            refusals[key] = refusals.get(key, 0) + 1
            if refusals[key] >= 2:
                dx, dy = DIRS[direction]
                stuck.add((tile[0] + dx, tile[1] + dy))
            if p.scene() == "battle":
                for _ in range(120):
                    p.confirm(10)
                    if p.scene() != "battle":
                        break
            tile = here(p)
            # The game contradicted the board: solve again from where we really
            # are, with the refused tile treated as solid.
            route = ma.solve(grid, data, start=tile, stones=stones,
                             extra_blocked=people_now(p, tile) | stuck)
            p.say("replan", f"{len(route) if route else 0} steps from {tile}")
            continue
        tile = after
        route.pop(0)
        # The model advances by the press this step made; the game's statue slides
        # are the game's business, and a refusal is the only thing that can
        # contradict the model.
        if tile in switch_at:
            stones = ma.pressed(stones, switch_at[tile], grid)
        p.say("step", f"({tile[0]},{tile[1]})" + (" press" if tile in switch_at else ""))

    p.say("end", f"at {tile}, goal {goal}")
    p.flush_speech("final")
    return 0 if tile == goal else 1


if __name__ == "__main__":
    sys.exit(main())
