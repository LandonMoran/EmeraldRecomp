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

import party  # noqa: E402
import party_build  # noqa: E402
from maps import DIRS, Grid  # noqa: E402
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


def fight(p, limit=220):
    """Puzzle 1 has trainers on the route; A on FIGHT's first move wins them."""
    presses = 0
    while p.scene() == "battle" and presses < limit:
        p.confirm(40)
        p.flush_speech(f"battle{presses + 1}")
        presses += 1
    return presses


def step_through(p, d, tag, tries=3):
    """One tile, clearing a cuttable tree when the room refuses the step.

    In puzzle 1 every dead end is a tree that asks "Would you like to CUT it?".
    The answer only lands after the question text has closed, so the pad keeps
    pressing: one A opens the question, the next ones choose YES and clear the
    "used CUT" message. Measured on the Petalburg nurse - a single press is not
    enough there either.
    """
    for _ in range(tries):
        fight(p)
        moved, o = p.step(d, settle=95)
        p.flush_speech(f"{tag}{_ + 1}")
        if moved:
            p.say(tag, f"({o['x'] - 7},{o['y'] - 7}) facing {o['facing']}")
            return "moved"
        # Anything the room said about the refusal belongs in the transcript:
        # the exit door's own message is the password the player has to read.
        message = p.ask(cmd="emerald_a11y_status").get("message") or ""
        if "locked" in message:
            p.flush_speech(f"{tag}-prompt")
            p.say(tag, f"door reached: {message}")
            return "door"
        if "CUT" in message or "boulder" in message:
            # A tree asks "Would you like to CUT it?" and a boulder asks
            # "Would you like to use STRENGTH?" - the same prompt. The first
            # press closes the text, the next answers YES.
            for _ in range(8):
                p.confirm(40)
                time.sleep(0.12)
            continue
        # A boulder is pushed by walking into it, and a stray message box (the
        # boulder's own line) freezes movement: dismiss it, wait, and walk again.
        p.flush_speech(f"{tag}-blocked")
        p.confirm(40)
        time.sleep(0.2)
        p.frames(50)
    return "blocked"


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
    if args.puzzle in HM_GATED:
        # A fainted or move-less party cannot use the room's own mechanic, and
        # the checkpoint is whatever the last fight left behind.
        party.boost(p)
        for slot in (0, 1):
            try:
                party_build.set_moves(p, slot, ["cut", "surf", "strength", "rock_smash"])
            except SystemExit:
                pass
    p.force_map(GROUP, num, entrance[0], entrance[1])
    time.sleep(0.6)
    if args.puzzle == 4:
        # Using Strength from the party menu sets FLAG_SYS_USE_STRENGTH, and the
        # game clears it on every map load - so it has to be set after the warp,
        # exactly as the menu would set it after walking in. Without it a boulder
        # refuses to move even with the move taught.
        p.ask(cmd="emerald_dev_flag", id=0x889, set=1)
    say("at", here(p))

    # Walk it the way a player would: replan from where you actually are, and
    # plan around the people standing in the room - the grid does not know about
    # them, and puzzle 1's own guide stands right on the route.
    tile = here(p)
    misses = 0
    # Tiles we refused to enter. A boulder that will not move (wall behind it)
    # is a wall for the rest of this room, and the path should go around it.
    stuck = set()
    for i in range(1, 200):
        if tile == exit_tile:
            break
        # Only tiles that actually refused a step are walls. Planning around every
        # object was worse than useless here: the room's trainers walk about, and a
        # person standing in a one-tile corridor turned a solvable room into "no
        # route" even though the person would have moved on.
        people = set()
        steps = grid.path(tile, exit_tile, blocked=(people | stuck) - {tile})
        if not steps:
            say(f"no route from {tile} to {exit_tile}")
            break
        outcome = step_through(p, steps[0], f"th{args.puzzle}")
        if outcome == "door":
            say(f"reached the locked door at {tile} after {i} steps")
            break
        if outcome == "blocked":
            # Something is standing in the way and will not move for a press: the
            # room's own trainers walk about. Give them a moment and replan.
            misses += 1
            # Do not write the tile off: in this room the thing in the way is a
            # boulder that only needed its STRENGTH question answered.
            if misses > 10:
                say(f"stopped at {tile} after {i} steps on the way to {exit_tile}")
                say(f"  wanted {steps[0]}, plan {steps[:4]}, people {sorted(people)}")
                break
            p.frames(60)
            time.sleep(0.3)
            tile = here(p)
            continue
        misses = 0
        # A boulder that refused last time may have just been moved aside (or
        # Strength just got switched on), so nothing stays written off for good.
        stuck.clear()
        tile = here(p)
        if i % 5 == 0:
            p.ask(cmd="emerald_a11y_action", action="read_status")
    time.sleep(0.6)
    say("ended at", here(p))
    return 0


if __name__ == "__main__":
    sys.exit(main())
