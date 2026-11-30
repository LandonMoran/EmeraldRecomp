"""Walk Mossdeep's statue maze from the door to Tate and Liza, on the live board.

The statue board is not modelled here: `emerald_dev_statues` returns what the mod
reads out of `SaveBlock1.objectEventTemplates`, the same array
`MoveRotatingTileObjects` rewrites, so every plan is made against the game's own
statue positions. That is also what the player's read key uses, which is the
point - a harness that knows better than the mod would hide the bug the player
hits.

Disclosed and no more than the audit allows: `party_build.add_second` writes a
real second slot, `restore_pp` and `party.boost` heal and arm the party, and
`force_map` puts the tester's hands at the gym door. The walk from there, the
switch presses and the battle are the pad and the spoken cues.

    python3 artifacts/playtest/mossdeep_board.py --walk
    python3 artifacts/playtest/mossdeep_board.py --leaders
"""

import argparse
import os
import sys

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
TRANSCRIPT = os.path.join(HERE, "reports", "mossdeep-door-route.txt")


class S:
    def __init__(self, pad):
        self.pad = pad

    def ask(self, **kw):
        return self.pad.ask(**kw)


def say(*args):
    print(*args, flush=True)


def direction(a, b):
    return {(1, 0): "east", (-1, 0): "west",
            (0, 1): "south", (0, -1): "north"}.get((b[0] - a[0], b[1] - a[1]))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--walk", action="store_true")
    ap.add_argument("--leaders", action="store_true")
    ap.add_argument("--checkpoint", default="petalburg-cleared")
    ap.add_argument("--enter", action="store_true")
    ap.add_argument("--resume", action="store_true",
                    help="carry on from the live position instead of reloading")
    args = ap.parse_args()

    grid = Grid("LAYOUT_MOSSDEEP_CITY_GYM")
    data = MA.load_map()
    p = Pad(transcript=TRANSCRIPT)
    log = Log(open(TRANSCRIPT + ".log", "a"))
    lines = []

    def note(text):
        lines.append(text)
        log.append(text)
        say(text)

    if not args.resume:
        Checkpoints(conn=S(p)).load(args.checkpoint)
        p.frames(100)
    if party.count(p) < 2:
        party_build.add_second(p)
        note("second party slot written: count %d" % party.count(p))
    party_build.restore_pp(p)
    # The gym's trainers are fought on the way, so the harness party is armed
    # hard enough that a stray critical hit cannot white the run out mid-walk.
    party.boost(p, hp=900, attack=999, defense=999, speed=999,
                sp_attack=999, sp_defense=999)
    note("party: %s" % ([lvl for lvl, _hp in party_levels(p)],))
    if args.enter:
        p.force_map(GROUP, NUM, MA.ENTRANCE[0], MA.ENTRANCE[1])
        p.frames(180)

    def board():
        r = p.ask(cmd="emerald_dev_statues")
        return {(x, y) for x, y in (tuple(t) for t in r.get("tiles", []))}

    if args.walk:
        pos = settled(p)
        stones = board()
        note("start %s, %d statues on the board" % (pos, len(stones)))
        steps = 0
        rounds = 0
        # Edges the game has refused. The map grid says a tile is open and the
        # game still will not take the step - an elevation the collision bits do
        # not carry (the switch tile at (8,6) only opens north and south). Each
        # refusal is remembered so the next plan goes around it.
        refused_tiles = set()
        while pos != GOAL and rounds < 60:
            rounds += 1
            # People move, and one of them standing in the lane is a refused
            # step the model cannot know about; the live list can be planned
            # around. The goal keeps its own tile: the leaders are people.
            people = p.npc_tiles() - {GOAL}
            plan = MA.solve(grid, data, start=pos, stones=stones,
                            extra_blocked=people | refused_tiles)
            if plan is None:
                note("no route from %s (%d statues)" % (pos, len(stones)))
                break
            note("plan from %s: %d steps" % (pos, len(plan)))
            for i, step in enumerate(plan):
                if (p.status().get("scene") != "overworld" or
                        p.ask(cmd="emerald_dev_state").get("controls_locked")):
                    fight_if_needed(p, "b%d" % steps, log)
                    p.flush_speech("b%d" % steps)
                    pos = settled(p)
                    stones = board()
                    note("after a trainer at %s, %d statues" % (pos, len(stones)))
                    break
                if step["op"] != "walk":
                    d = direction(pos, tuple(step["from"]))
                    if d:
                        p.walk(d, 1)
                        steps += 1
                    p.frames(70)
                    pos = settled(p)
                    note("panel to %s (live %s)" % (step["to"], pos))
                    stones = board()
                    if pos != tuple(step["to"]):
                        pos = pos
                    continue
                before = stones
                p.walk(step["dir"], 1)
                steps += 1
                live = settled(p)
                if live == pos:
                    # Usually a person in the lane, and people move: pause, then
                    # let the outer loop re-plan around whoever is standing there.
                    note("refused %s at %s (closing %s)"
                         % (step["dir"], pos, tuple(step["to"])))
                    refused_tiles.add(tuple(step["to"]))
                    p.ask(cmd="emerald_a11y_action", action="read_status")
                    p.frames(22)
                    p.flush_speech("blocked%d" % steps)
                    p.frames(45)
                    pos = settled(p)
                    stones = board()
                    break
                pos = live
                stones = board()
                if stones != before:
                    note("switch: board changed at %s (%d -> %d statues)"
                         % (pos, len(before), len(stones)))
                # A player presses the read key; the transcript is what that
                # key says, so the walk presses it too - every fourth step and
                # whenever a step is refused, which is exactly where the statue
                # and person obstruction lines matter.
                if (i + 1) % 4 == 0:
                    p.ask(cmd="emerald_a11y_action", action="read_status")
                    p.frames(22)
                    p.flush_speech("read%d" % steps)
                if (i + 1) % 5 == 0:
                    note("at %s after %d steps" % (pos, steps))
        note("walk ended at %s after %d steps" % (settled(p), steps))

    if args.leaders:
        pos = settled(p)
        if pos != GOAL:
            note("not on the leaders' tile (%s)" % (pos,))
            return
        p.walk("north", 1)
        p.frames(50)
        for i in range(30):
            p.confirm(90)
            p.frames(50)
            p.flush_speech("talk%d" % i)
            if p.status().get("scene") == "battle":
                note("the battle started after %d presses" % (i + 1))
                break
        for rnd in range(50):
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
        note("badge %s: %s" % (hex(BADGE), badge))
        note("FLAG_DEFEATED_MOSSDEEP_GYM: %s" % (gym,))
        note("party after: %s" % (party_levels(p),))
        note("position after: %s" % (here(p),))
        if badge:
            Checkpoints(conn=S(p)).save("mossdeep-door-cleared",
                                        note="Tate and Liza beaten after the door walk")
            note("checkpoint mossdeep-door-cleared")
    log.fh.close()


if __name__ == "__main__":
    main()
