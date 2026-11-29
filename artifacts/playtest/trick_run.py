"""Run a planned Trick House route with the pad and report the room's own signal.

The plan comes from `trick_plan.bfs`, which works on the room's data; this walks
it one pad press at a time, checks every landing tile, handles a trainer's battle
or a message box on the way, and finally presses A on the scroll and reads
`VAR_TRICK_HOUSE_PUZZLE_N_STATE` back through the dev port. A room is only called
finished when that variable reads 1 (or the run has left the room forward).

    python3 artifacts/playtest/trick_run.py --puzzle 3 [--parity 0|1]
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import trick_plan as tp  # noqa: E402
from maps import DIRS, Grid, npc_tiles  # noqa: E402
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


def settle_field(p, limit=80):
    """Leave a battle or a menu; A answers fights, B backs out of a menu."""
    n = 0
    while n < limit and p.scene() != "overworld":
        s = p.scene()
        if s in ("party", "menu", "summary", "bag"):
            p.cancel(20)
            p.frames(150)
        else:
            p.confirm(55)
            p.frames(165)
        n += 1
    return n


def plan_for(puzzle, parity, start=ENTRANCE):
    grid = Grid(f"LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE{puzzle}")
    scroll = tp.SCROLL[puzzle]
    goals = [(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()]
    # the room's trainers and item balls are solid; a route through them cannot
    # be walked, so they are walls in the plan (their tiles are in the map data)
    people = set(npc_tiles(f"Route110_TrickHousePuzzle{puzzle}"))
    if puzzle == 2:
        # each plate opens exactly one shutter tile; start with them all closed
        shut = {(1, 13), (5, 6), (7, 15), (14, 12)}
        return tp.bfs_multi(grid, start, goals, buttons=tp.P2_BUTTONS,
                            shutters=shut, blocked=set(tp.EXITS) | people)
    if puzzle == 3:
        return tp.bfs(grid, start, goals, blocked=set(tp.EXITS) | people, stateful=True,
                      start_parity=parity)
    if puzzle == 7:
        return tp.bfs(grid, start, goals, blocked=set(tp.EXITS) | people,
                      edges=tp.pad_edges(7))
    if puzzle == 8:
        return tp.bfs8(grid, start, goals, blocked=set(tp.EXITS) | people)
    return tp.bfs(grid, start, goals, blocked=set(tp.EXITS) | people)


def run(p, puzzle, plan):
    """Execute the plan; return (tile, ok, notes)."""
    notes = []
    for i, step in enumerate(plan):
        d = step[0]
        want = step[1]
        for attempt in (0, 1, 2):
            if p.scene() != "overworld":
                settle_field(p)
                p.frames(200)
            moved, o = p.step(d, settle=115)
            landed = (o["x"] - 7, o["y"] - 7)
            if p.scene() != "overworld":
                settle_field(p)
                p.frames(220)
                landed = tile(p)
            if moved and landed != want:
                notes.append(("warp", i, d, want, landed))
            if moved or landed == want:
                break
            drain(p, f"blocked{i}{d}")
            # the room's own obstruction answers here: a rock that wants ROCK
            # SMASH, a doll's quiz, a plate that swaps the doors
            for _ in range(3):
                p.confirm(75)
                p.frames(280)
                drain(p, f"ans{i}{d}")
                if p.scene() not in ("overworld", "battle"):
                    continue
                break
            if p.scene() != "overworld":
                settle_field(p)
            p.frames(420)
        else:
            notes.append(("stuck", i, d, want, tile(p)))
            return tile(p), False, notes
        if tile(p) != landed:
            notes.append(("drift", i, landed, tile(p)))
    return tile(p), True, notes


def near(tile_now, scroll):
    return abs(tile_now[0] - scroll[0]) + abs(tile_now[1] - scroll[1]) == 1


def drive(p, puzzle, parity=0, max_moves=200, edges=None, extra_blocked=(), talk=True):
    """Walk the room by re-planning from wherever the pad actually left us.

    A fixed list breaks the moment a pad teleports the player, so every move is
    planned from the current tile instead: the planner is asked for the way to the
    scroll, one step is taken, and the game's answer decides the next plan.
    Trainers and item balls are walls; if that leaves no route the same search is
    repeated with them walkable, which is when a battle has to be fought.
    """
    grid = Grid(f"LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE{puzzle}")
    scroll = tp.SCROLL[puzzle]
    goals = [(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()]
    people = set(npc_tiles(f"Route110_TrickHousePuzzle{puzzle}")) | set(extra_blocked)
    blocked = set(tp.EXITS) | set(extra_blocked)
    stuck = set()
    edges = edges or {}
    notes = []
    for move in range(max_moves):
        here = tile(p)
        if near(here, scroll):
            return here, True, notes
        if p.scene() != "overworld":
            settle_field(p)
            p.frames(240)
        plan = None
        for people_block in (people, set()):
            plan = tp.bfs(grid, here, goals, blocked=blocked | stuck | people_block,
                          edges=edges, stateful=(puzzle == 3), start_parity=parity)
            if plan:
                break
        if not plan:
            notes.append(("no route from", here, sorted(stuck)[:6]))
            return here, False, notes
        d, want = plan[0][0], plan[0][1]
        moved, o = p.step(d, settle=120)
        landed = (o["x"] - 7, o["y"] - 7)
        if p.scene() != "overworld":
            settle_field(p)
            p.frames(260)
            landed = tile(p)
            notes.append(("battle", move, d, landed))
            continue
        if not moved or landed != want:
            if not moved:
                drain(p, f"blk{move}{d}")
                if talk:
                    p.confirm(75)
                    p.frames(300)
                    drain(p, f"ans{move}{d}")
                if p.scene() != "overworld":
                    settle_field(p)
                    p.frames(260)
                    continue
            if landed != want and moved:
                notes.append(("warp", move, want, landed))
                continue
            stuck.add(want)
            notes.append(("stuck", move, d, want))
    return tile(p), False, notes


def read_scroll(p, puzzle):
    scroll = tp.SCROLL[puzzle]
    here = tile(p)
    dx, dy = scroll[0] - here[0], scroll[1] - here[1]
    d = ("right" if dx > 0 else "left") if dx else ("down" if dy > 0 else "up")
    for _ in range(2):
        p.action(d, 50)
        p.frames(160)
    for _ in range(4):
        p.confirm(85)
        p.frames(330)
        drain(p, "scroll")
        if p.scene() != "overworld":
            settle_field(p)
            p.frames(200)
    return p.ask(cmd="emerald_dev_var", id=tp.STATE[puzzle])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    ap.add_argument("--parity", type=int, default=0)
    ap.add_argument("--break-rock", default="")
    args = ap.parse_args()
    n = args.puzzle
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    before = p.ask(cmd="emerald_dev_var", id=tp.STATE[n])
    say(f"VAR before {before}")
    p.force_map(29, 2 + n, ENTRANCE[0], ENTRANCE[1])
    p.ask(cmd="emerald_dev_free")
    p.frames(240)
    settle_field(p)
    drain(p, "in")
    if args.break_rock:
        # the room's own gate: break the rock with the pad, then plan from where
        # that leaves the player
        import rock_sweep as rs
        rx, ry = (int(v) for v in args.break_rock.split(","))
        res = rs.try_rock(p, f"TrickHousePuzzle{n}", 29, 2 + n,
                          Grid(f"LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE{n}"), (rx, ry))
        say("rock", (res or {}).get("result"), "walked", (res or {}).get("walked_onto"))
        drain(p, "rock")
    start = tile(p)
    plan = plan_for(n, args.parity, start)
    say(f"puzzle {n}: from {start}, plan {len(plan) if plan else None} steps")
    if not plan:
        return 0
    end, ok, notes = run(p, n, plan)
    say("ended", end, "ok", ok, "notes", notes[-4:])
    drain(p, "end")
    scroll = tp.SCROLL[n]
    if abs(end[0] - scroll[0]) + abs(end[1] - scroll[1]) == 1:
        say("reading scroll")
        say("VAR after", read_scroll(p, n))
    else:
        say("not beside the scroll; VAR", p.ask(cmd="emerald_dev_var", id=tp.STATE[n]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
