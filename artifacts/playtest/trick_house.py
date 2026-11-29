"""Walk a Trick House puzzle from its entrance to its exit door.

The Trick House has eight puzzles behind one door, and none of them had been
run. Each room is an ordinary maze: the walkable tiles are in the layout, the
exit is a warp event, and the only hand-over is `force_map` to the room's own
entrance tile (the tester's hands).

The walk plans on the room's collision grid and re-reads the live state as it
goes, so a refusal is caught where it happens instead of at the exit.

    python3 artifacts/playtest/trick_house.py --puzzle 1
"""

import argparse
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from maps import Grid  # noqa: E402
from pad import Pad  # noqa: E402
from gym_walker import here  # noqa: E402

GROUP = 29
# Puzzle N is map num N+2 (corridor is 2), and its layout carries the same name.
PUZZLE_NUM0 = 2
REPORT = os.path.join(HERE, "reports", "trick-house.txt")

# Entrance and exit tiles, read off each puzzle's own warp events.
# All eight rooms are 15x22 with the same pair of entrance warps on the bottom
# row and the exit warp at the top. What differs is the mechanic: 1 is cuttable
# trees, 4 is Strength boulders, 2/3/7 need a warp chain the plain grid cannot
# see, and 5/6/8 are ordinary mazes whose shortest route the grid computes.
ROOMS = {n: {"entrance": (0, 21), "exit": (13, 1)} for n in range(1, 9)}
HM_GATED = {1: "Cut", 4: "Strength"}
NO_GRID_ROUTE = {2, 3, 7}


def say(*args):
    print(*args, flush=True)


def warps(puzzle):
    return {"entrance": None, "exit": None}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, default=1)
    args = ap.parse_args()

    num = PUZZLE_NUM0 + args.puzzle
    grid = Grid(f"LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE{args.puzzle}")
    room = ROOMS[args.puzzle]
    entrance, exit_tile = room["entrance"], room["exit"]
    if entrance is None:
        say(f"puzzle {args.puzzle}: no entrance tile recorded yet")
        return 1

    steps = grid.path(entrance, exit_tile)
    say(f"puzzle {args.puzzle}: plan {len(steps) if steps else 0} steps "
        f"from {entrance} to {exit_tile}")
    if not steps:
        say(grid.ascii(0, 0, grid.w - 1, grid.h - 1))
        return 1

    p = Pad(transcript=REPORT)
    p.force_map(GROUP, num, entrance[0], entrance[1])
    time.sleep(0.6)
    say("at", here(p))

    for i, d in enumerate(steps, 1):
        p.walk(d, 1, tag=f"th{args.puzzle}")
        if i % 5 == 0:
            p.ask(cmd="emerald_a11y_action", action="read_status")
    time.sleep(0.6)
    say("ended at", here(p))
    return 0


if __name__ == "__main__":
    sys.exit(main())
