"""Walk Mossdeep's modelled route and fight Tate and Liza, by ear.

`mossdeep_arrows.py` models the mechanic from the engine: a switch slides every
statue standing on an arrow of its colour one tile along that arrow, and a switch
fires by being *stepped on*. Its 40-step route is exact, so this follows it and
reads the game only where it has to: whenever a battle takes the pad, and every
eighth step, to catch drift. Presses are tracked here, because the object table
only holds the statues near the camera.

Disclosed: `party_build.add_second` writes a real second slot, `restore_pp` and
`party.boost` heal and arm the party, and `force_map` puts the tester's hands at
the gym door. The rest is the pad and the spoken cues.

    python3 artifacts/playtest/mossdeep_go.py --phase walk
    python3 artifacts/playtest/mossdeep_go.py --phase leaders
"""

import argparse
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import party  # noqa: E402
import party_build  # noqa: E402
import mossdeep_arrows as MA  # noqa: E402
from pad import Pad  # noqa: E402
from checkpoints import Checkpoints  # noqa: E402
from gym_walk import fight_if_needed  # noqa: E402
from gym_walker import here  # noqa: E402
from gym_graph import settled  # noqa: E402
from leader_fight import Log, party_levels  # noqa: E402
from maps import Grid  # noqa: E402

GROUP, NUM = 14, 0
GOAL = (23, 8)
BADGE = 0x86D
GYM_DEFEAT = 1270
TRANSCRIPT = os.path.join(HERE, "reports", "mossdeep-ear-walk.txt")
STATE = os.path.join(HERE, "reports", "mossdeep-go-state.json")


class S:
    def __init__(self, pad):
        self.pad = pad

    def ask(self, **kw):
        return self.pad.ask(**kw)


def say(*args):
    print(*args, flush=True)


def direction(a, b):
    """Pad direction that steps from tile a to adjacent tile b."""
    return {(1, 0): "east", (-1, 0): "west",
            (0, 1): "south", (0, -1): "north"}.get((b[0] - a[0], b[1] - a[1]))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--phase", default="walk", choices=["walk", "leaders"])
    ap.add_argument("--checkpoint", default="petalburg-cleared")
    ap.add_argument("--enter", action="store_true", help="put the player at the door")
    args = ap.parse_args()

    grid = Grid("LAYOUT_MOSSDEEP_CITY_GYM")
    data = MA.load_map()
    switch_at = MA.switches(data)
    p = Pad(transcript=TRANSCRIPT)
    log = Log(open(TRANSCRIPT + ".log", "a"))

    stones = set(MA.statues(data))
    steps = 0
    if os.path.exists(STATE):
        import json
        with open(STATE) as fh:
            st = json.load(fh)
        stones = {tuple(t) for t in st["stones"]}
        steps = int(st.get("steps", 0))

    Checkpoints(conn=S(p)).load(args.checkpoint)
    p.frames(100)
    if party.count(p) < 2:
        party_build.add_second(p)
        log.append("second party slot written: count %d" % party.count(p))
    party_build.restore_pp(p)
    party.boost(p)
    log.append("party: %s" % ([lvl for lvl, _hp in party_levels(p)],))
    if args.enter:
        p.force_map(GROUP, NUM, MA.ENTRANCE[0], MA.ENTRANCE[1])
        p.frames(180)
        stones = set(MA.statues(data))
    say("start", here(p), "statues", len(stones))

    def save():
        import json
        Checkpoints(conn=S(p)).save("mossdeep-go", note="at %s" % (settled(p),))
        with open(STATE, "w") as fh:
            json.dump({"stones": sorted(stones), "steps": steps}, fh)

    if args.phase == "walk":
        pos = settled(p)
        rounds = 0
        refused_tiles = set()
        while pos != GOAL and rounds < 12:
            rounds += 1
            plan = MA.solve(grid, data, start=pos, stones=stones,
                            extra_blocked=refused_tiles)
            if plan is None:
                log.append("no route from %s" % (pos,))
                say("no route from", pos)
                break
            say("plan from", pos, ":", len(plan), "steps")
            for i, step in enumerate(plan):
                if step["op"] != "walk":
                    # The panel's step is part of the warp, not a walk: the model
                    # enters the panel tile and lands on its partner. Walk that
                    # one tile, or the rest of the plan runs from the wrong room.
                    d = direction(pos, tuple(step["from"]))
                    if d:
                        p.walk(d, 1)
                        steps += 1
                    p.frames(60)
                    pos = tuple(step["to"])
                    continue
                if (p.status().get("scene") != "overworld" or
                        p.ask(cmd="emerald_dev_state").get("controls_locked")):
                    fight_if_needed(p, "b%d" % steps, log)
                    p.flush_speech("b%d" % steps)
                    pos = settled(p)
                    save()
                    break
                moved = p.walk(step["dir"], 1)
                steps += 1
                if not moved:
                    pos = settled(p)
                    say("refused", step["dir"], "at", pos, "(plan wanted",
                        step["to"], ")")
                    # A refusal means the board here is not the board this walk
                    # tracked: a press landed on a different turn than modelled.
                    # The object table holds every statue near the camera, so
                    # those tiles are replaced with what the game reports.
                    live = p.statue_tiles()
                    near = {t for t in stones
                            if abs(t[0] - pos[0]) <= 14 and abs(t[1] - pos[1]) <= 14}
                    stones = (stones - near) | live
                    refused_tiles.add(tuple(step["to"]))
                    log.append("board re-read at %s: %d nearby statues live; "
                               "%s closed" % (pos, len(live), step["to"]))
                    say("board re-read:", len(near), "->", len(live),
                        "closed", step["to"])
                    save()
                    break
                pos = tuple(step["to"])
                if pos in switch_at:
                    colour = switch_at[pos]
                    stones = set(MA.pressed(tuple(sorted(stones)), colour, grid))
                    log.append("stepped on the %s switch at %s"
                               % (MA.COLOURS[colour], pos))
                    say("switch", MA.COLOURS[colour], pos)
                    save()
                elif (i + 1) % 8 == 0:
                    live = settled(p)
                    if live != pos:
                        say("drift: wanted", pos, "live", live)
                        pos = live
                        break
                    say("at", pos)
        say("walk phase ended at", settled(p), "steps", steps)
        save()

    if args.phase == "leaders":
        pos = settled(p)
        say("at", pos)
        if pos != GOAL:
            say("not on the leaders' tile; walk first")
            return
        CHECK = "mossdeep-go"
        p.walk("north", 1)
        p.frames(50)
        for i in range(30):
            p.confirm(90)
            p.frames(50)
            p.flush_speech("talk%d" % i)
            if p.status().get("scene") == "battle":
                log.append("the battle started after %d presses" % (i + 1))
                say("battle started")
                break
        for rnd in range(40):
            if p.status().get("scene") == "battle":
                fight_if_needed(p, "l%d" % rnd, log)
                p.flush_speech("l%d" % rnd)
                continue
            if p.ask(cmd="emerald_dev_state").get("controls_locked"):
                p.confirm(90)
                p.frames(50)
                p.flush_speech("t%d" % rnd)
                continue
            break
        for i in range(40):
            p.confirm(90)
            p.frames(50)
            p.flush_speech("prize%d" % i)
        badge = p.ask(cmd="emerald_dev_flag", id=BADGE).get("value")
        gym = p.ask(cmd="emerald_dev_flag", id=GYM_DEFEAT).get("value")
        log.append("badge flag %s: %s" % (hex(BADGE), badge))
        log.append("FLAG_DEFEATED_MOSSDEEP_GYM: %s" % (gym,))
        log.append("party after: %s" % (party_levels(p),))
        log.append("position after: %s" % (here(p),))
        say("badge", badge, "gym", gym, "party", party_levels(p))
        if badge:
            Checkpoints(conn=S(p)).save("mossdeep-ear-cleared",
                                        note="Tate and Liza beaten after the walk")
            say("checkpoint mossdeep-ear-cleared")
        log.fh.close()


if __name__ == "__main__":
    main()
