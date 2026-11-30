"""Read the field puzzles out of the running build: boulders, cracked floors
and the Trick House.

Every line in the transcript is the build's own speech, captured from the text
printer and the cue sink. The harness's only hand-over is `force_map`, the
tester's hands, which puts the player in the room; the press and the read key
are the pad.

The boulder is Trick House puzzle 4's, not Fiery Path's: same object, same code
path, and no trainer shares the room, so the capture is the boulder and nothing
else. Fiery Path's boulders stand in a Hex Maniac's line of sight.

    python3 artifacts/playtest/field_cues.py
"""

import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from pad import Pad  # noqa: E402
from gym_walker import here  # noqa: E402

TRANSCRIPT = os.path.join(HERE, "reports", "field-cues.txt")

# Trick House puzzle 4 is the one that uses a Strength boulder (10 of them), and
# it holds no trainers.
TRICK_HOUSE_PUZZLE_4 = (29, 6)
BOULDER = (5, 16)
# Sky Pillar 1F is the cracked-floor room: the read key should name the ride.
SKY_PILLAR_1F = (24, 79)
# The Trick House puzzle rooms are group 29, nums 3..10.
TRICK_HOUSE_PUZZLE_1 = (29, 3)


def say(*args):
    print(*args, flush=True)


def read(p, label):
    out = p.ask(cmd="emerald_a11y_action", action="read_status")
    say(label, "->", out)
    return out


def main():
    p = Pad(transcript=TRANSCRIPT)

    # ── A Strength boulder, faced from the south ────────────────────────────
    p.force_map(TRICK_HOUSE_PUZZLE_4[0], TRICK_HOUSE_PUZZLE_4[1],
                BOULDER[0], BOULDER[1] + 1)
    say("Trick House 4 at", here(p))
    time.sleep(0.6)
    # Pressing north into the boulder is refused, which is what makes the field
    # layer turn and speak it.
    p.walk("north", 1, tag="face-boulder-south")
    time.sleep(0.8)
    # From the north side the push direction and what stands behind it change.
    p.force_map(TRICK_HOUSE_PUZZLE_4[0], TRICK_HOUSE_PUZZLE_4[1],
                BOULDER[0], BOULDER[1] - 1)
    time.sleep(0.6)
    p.walk("south", 1, tag="face-boulder-north")
    time.sleep(0.8)
    # And from the west, where the push runs east along the corridor.
    p.force_map(TRICK_HOUSE_PUZZLE_4[0], TRICK_HOUSE_PUZZLE_4[1],
                BOULDER[0] - 1, BOULDER[1])
    time.sleep(0.6)
    p.walk("east", 1, tag="face-boulder-west")
    time.sleep(0.8)
    read(p, "trick house 4")

    # ── Sky Pillar's cracked floor: the ride is the fact ────────────────────
    p.force_map(SKY_PILLAR_1F[0], SKY_PILLAR_1F[1], 7, 7)
    say("Sky Pillar 1F at", here(p))
    time.sleep(0.8)
    read(p, "sky pillar")

    # ── The Trick House, puzzle 1 ───────────────────────────────────────────
    p.force_map(TRICK_HOUSE_PUZZLE_1[0], TRICK_HOUSE_PUZZLE_1[1], 7, 20)
    say("Trick House 1 at", here(p))
    time.sleep(0.8)
    read(p, "trick house 1")

    say("done")


if __name__ == "__main__":
    main()
