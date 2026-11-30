"""Teach the field moves and use them.

A party member knowing the move is the difference between "You have Cut" and a
tree that actually falls. This grants the HMs, sets the badge that gates
Strength, teaches slot 0 the four field moves through the party cipher, and then
cuts the Trick House's first tree with the same A-presses a player makes.

    python3 artifacts/playtest/field_moves.py --cut
"""

import argparse
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import party  # noqa: E402
import party_build  # noqa: E402
from pad import Pad  # noqa: E402

HMS = {"cut": 339, "surf": 341, "strength": 342,
       "rock_smash": 344, "waterfall": 345, "dive": 346}
BADGES = {"stone": 0x867, "knuckle": 0x868, "dynamo": 0x869,
          "heat": 0x86A, "balance": 0x86B, "feather": 0x86C,
          "mind": 0x86D, "rain": 0x86E}
REPORT = os.path.join(HERE, "reports", "field-moves.txt")


def say(*args):
    print(*args, flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cut", action="store_true")
    ap.add_argument("--port", type=int, default=19892)
    args = ap.parse_args()

    p = Pad(transcript=REPORT)
    for name, item in HMS.items():
        p.ask(cmd="emerald_dev_give", item=item, qty=1)
    for name in ("heat", "stone", "knuckle", "dynamo", "balance", "mind", "rain",
                 "feather"):
        p.ask(cmd="emerald_dev_flag", id=BADGES[name], **{"set": 1})
    # A fainted party member cannot use a field move, and this checkpoint's
    # party was at 0 HP after the last fight - the tree prompt appeared and went
    # nowhere until the HP was restored.
    party.boost(p)
    # The debug server takes one client at a time, so the pad's own connection
    # is the one the party cipher writes through.
    for slot in (0, 1):
        try:
            say(f"slot {slot} moves:",
                party_build.set_moves(p, slot, ["cut", "surf", "strength", "rock_smash"]))
        except SystemExit as err:
            say(f"slot {slot}: {err}")

    if args.cut:
        # Trick House puzzle 1, tree at (11,16), approached from the south. The
        # press is refused, which turns the player north; A then offers the cut
        # and A again confirms it.
        p.force_map(29, 3, 11, 17)
        time.sleep(0.6)
        p.walk("north", 1, tag="cut-face")
        time.sleep(0.7)
        p.confirm(30)          # A on the tree: "Would you like to CUT it?"
        time.sleep(1.2)
        p.confirm(30)          # yes
        time.sleep(2.2)        # the tree falls
        p.walk("north", 1, tag="cut-through")
        time.sleep(0.6)
        say("after cut:", p.obj())
    say("done")


if __name__ == "__main__":
    main()
