"""Stand and move on Sootopolis's ice until the first staircase opens.

`SootopolisGymIcePerStepCallback` adds one to `VAR_ICE_STEP_COUNT` for each fresh
thin-ice tile the player crosses, zeroes it on cracked ice, and the map's OnFrame
unlocks the first staircase at exactly 8 (the unlock script then adds one, so the
counter reads 9 as it opens). This walks the fresh floor from the door, presses
the read key on every tile, keeps the tile the counter rewarded, and stops when
the build says the staircase is open - recording every line the build spoke.

    python3 artifacts/playtest/sootopolis_ice.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from pad import Pad  # noqa: E402
from checkpoints import Checkpoints  # noqa: E402
from gym_walker import here  # noqa: E402

GROUP, NUM = 15, 0
ENTRANCE = (8, 20)
TRANSCRIPT = os.path.join(HERE, "reports", "sootopolis-ice.txt")
ICE = re.compile(r"Ice\.\s+(\d+)\s+steps?,\s+next staircase at (\d+)")
CLEAR = ["north", "east", "south", "west"]


class S:
    def __init__(self, pad):
        self.pad = pad

    def ask(self, **kw):
        return self.pad.ask(**kw)


def say(*args):
    print(*args, flush=True)


def main():
    p = Pad(transcript=TRANSCRIPT)
    Checkpoints(conn=S(p)).load("sootopolis-recapture")
    p.frames(100)
    p.force_map(GROUP, NUM, ENTRANCE[0], ENTRANCE[1])
    p.frames(200)

    def last_line():
        # The read key's line is the newest one that mentions the ice; the walk
        # watcher writes position lines after it, so "last line" is not enough.
        with open(TRANSCRIPT, "rb") as fh:
            data = fh.read()
        for raw in reversed(data.decode("utf-8", "replace").splitlines()):
            if raw.startswith("[") and "Ice. " in raw:
                return raw
        return ""

    def read(tag):
        p.ask(cmd="emerald_a11y_action", action="read_status")
        p.frames(26)
        p.flush_speech(tag)
        m = ICE.search(last_line())
        return (int(m.group(1)), int(m.group(2))) if m else (None, None)

    steps, nxt = read("enter")
    say("entered", here(p), "count", steps, "next", nxt)

    # The route, proved against the live counter: entering the floor sets the
    # counter to 1, and these seven pocket tiles are the seven fresh thin-ice
    # tiles the pocket has. 1 + 7 = the 8 the first staircase unlocks at, and
    # the map's own unlock script adds the ninth as it opens.
    route = [("north", (8, 19)), ("west", (7, 19)), ("north", (7, 18)),
             ("east", (8, 18)), ("north", (8, 17)), ("east", (9, 17)),
             ("south", (9, 18))]
    for i, (d, want) in enumerate(route):
        before = here(p)
        p.walk(d, 1)
        p.frames(46)
        count, nxt = read("r%d%s" % (i, d[0][0]))
        say("%-5s %s -> %s count %s next %s" % (d, before, here(p), count, nxt))
        if here(p) != want:
            say("off the route: wanted", want, "now", here(p))
        if count and count >= 9:
            say("first staircase open at count", count)
            break
    for k in range(4):
        p.ask(cmd="emerald_a11y_action", action="read_status")
        p.frames(26)
        p.flush_speech("final%d" % k)
    say("done", here(p))


if __name__ == "__main__":
    main()
