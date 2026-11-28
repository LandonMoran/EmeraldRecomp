"""Walk Mossdeep's statue maze from the entrance to Tate and Liza, and beat them.

The route comes from `mossdeep_arrows.py`, which models the mechanic exactly: a
switch slides every statue standing on an arrow of its colour one tile along that
arrow, and a switch fires by being *stepped on*. Only the statues near the camera
exist in the game's object table, so the whole board is tracked here instead -
every press is one this walk made - and a checkpoint plus that board are written
to `reports/mossdeep-walk-state.json` every few steps. An attempt that stalls is
therefore resumed, not repeated, and no dev warp is used to reach the leaders.

Disclosed, and no more than the audit already allows: a second party slot is
written with the game's own species data (`party_build.add_second`), the party's
PP and battle stats are restored (`restore_pp`, `party.boost`), and the tester's
hands put the player at the gym door with `force_map`. Everything after that is
the pad and the spoken cues, and the transcript records what the game said.

    python3 artifacts/playtest/mossdeep_walk.py [--budget 240]
"""

import argparse
import json
import os
import signal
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
BADGE = 0x86D            # FLAG_BADGE07_GET (MIND BADGE)
GYM_DEFEAT = 1270        # FLAG_DEFEATED_MOSSDEEP_GYM
TRANSCRIPT = os.path.join(HERE, "reports", "mossdeep-ear-walk.txt")
STATE = os.path.join(HERE, "reports", "mossdeep-walk-state.json")


class S:
    def __init__(self, pad):
        self.pad = pad

    def ask(self, **kw):
        return self.pad.ask(**kw)


def say(*args):
    print(*args, flush=True)


class Walk:
    def __init__(self):
        self.grid = Grid("LAYOUT_MOSSDEEP_CITY_GYM")
        self.data = MA.load_map()
        self.switch_at = MA.switches(self.data)
        self.p = Pad(transcript=TRANSCRIPT)
        self.log = Log(open(TRANSCRIPT + ".log", "a"))
        self.state = {}
        if os.path.exists(STATE):
            with open(STATE) as fh:
                self.state = json.load(fh)
        self.stones = {tuple(t) for t in self.state.get("stones", [])}
        self.steps = int(self.state.get("steps", 0))
        self.stall = 0

    def save_state(self, checkpoint=None):
        out = {"stones": sorted(self.stones), "steps": self.steps,
               "checkpoint": checkpoint or self.state.get("checkpoint", "")}
        with open(STATE, "w") as fh:
            json.dump(out, fh, indent=1)
        self.state = out

    def begin(self):
        p = self.p
        if self.state.get("checkpoint"):
            Checkpoints(conn=S(p)).load(self.state["checkpoint"])
            p.frames(120)
            self.log.append("resumed from %s at %s with %d statues tracked"
                            % (self.state["checkpoint"], here(p), len(self.stones)))
            say("resumed", here(p))
            return
        Checkpoints(conn=S(p)).load("petalburg-cleared")
        p.frames(60)
        if party.count(p) < 2:
            party_build.add_second(p)
            self.log.append("second party slot written: count %d" % party.count(p))
        party_build.restore_pp(p)
        party.boost(p)
        self.log.append("party ready: %s" % ([lvl for lvl, _hp in party_levels(p)],))
        p.force_map(GROUP, NUM, MA.ENTRANCE[0], MA.ENTRANCE[1])
        p.frames(180)
        self.stones = set(MA.statues(self.data))
        self.save_state()
        self.log.append("at the gym door: %s, scene %s"
                        % (here(p), p.status().get("scene")))
        say("start", here(p))

    def run(self, until):
        """Follow the plan a tile at a time and resync every few steps.

        Asking the game where it is after *every* step doubles the cost of the
        walk and is where attempts stalled before. The plan is exact, so it is
        followed; the position is read every fourth step, after a battle (which
        owns the pad for a while), and whenever a step is refused.
        """
        p = self.p
        while time.time() < until:
            cur = settled(p)
            if cur == GOAL:
                say("at the leaders' room")
                break
            plan = MA.solve(self.grid, self.data, start=cur, stones=self.stones)
            if plan is None:
                self.log.append("no route from %s (%d statues tracked)"
                                % (cur, len(self.stones)))
                say("no route from", cur)
                break
            pos = cur
            for i, step in enumerate(plan):
                if time.time() >= until:
                    break
                if step["op"] != "walk":
                    p.frames(50)
                    pos = tuple(step["to"])
                    continue
                before = pos
                moved = p.walk(step["dir"], 1)
                self.steps += 1
                if moved:
                    pos = tuple(step["to"])
                else:
                    pos = settled(p)
                if pos in self.switch_at:
                    colour = self.switch_at[pos]
                    self.stones = set(MA.pressed(tuple(sorted(self.stones)),
                                                 colour, self.grid))
                    self.log.append("stepped on the %s switch at %s"
                                    % (MA.COLOURS[colour], pos))
                    say("switch", MA.COLOURS[colour], pos)
                    Checkpoints(conn=S(p)).save(
                        "mossdeep-route", note="after the %s switch at %s"
                        % (MA.COLOURS[colour], pos))
                    self.save_state(checkpoint="mossdeep-route")
                if p.status().get("scene") != "overworld":
                    fight_if_needed(p, "fight%d" % self.steps, self.log)
                    p.flush_speech("fight%d" % self.steps)
                    pos = settled(p)
                    Checkpoints(conn=S(p)).save(
                        "mossdeep-route", note="after a trainer at %s" % (pos,))
                    self.save_state(checkpoint="mossdeep-route")
                    break
                if moved and pos not in self.switch_at and (i + 1) % 4 == 0:
                    live = settled(p)
                    if live != pos:
                        say("off plan: wanted", pos, "live", live)
                        pos = live
                if not moved and pos == before:
                    self.stall += 1
                    self.log.append("refused %s from %s" % (step["dir"], before))
                    say("refused", step["dir"], "from", before)
                    if self.stall >= 3:
                        break
                    continue
                self.stall = 0
                p.flush_speech("s%d" % self.steps)
        say("walk ended at", settled(p), "after", self.steps, "steps")

    def leaders(self):
        p = self.p
        if settled(p) != GOAL:
            say("not at the leaders yet")
            return False
        self.save_state(checkpoint="mossdeep-route")
        p.walk("north", 1)
        p.frames(50)
        for i in range(30):
            p.confirm(90)
            p.frames(50)
            p.flush_speech("talk%d" % i)
            if p.status().get("scene") == "battle":
                self.log.append("the battle started after %d presses" % (i + 1))
                break
        for rnd in range(60):
            st = p.status()
            if st.get("scene") == "battle":
                fight_if_needed(p, "battle%d" % rnd, self.log)
                p.flush_speech("battle%d" % rnd)
                continue
            if p.ask(cmd="emerald_dev_state").get("controls_locked"):
                p.confirm(90)
                p.frames(50)
                p.flush_speech("text%d" % rnd)
                continue
            break
        for i in range(40):
            p.confirm(90)
            p.frames(50)
            p.flush_speech("prize%d" % i)
        badge = p.ask(cmd="emerald_dev_flag", id=BADGE).get("value")
        self.log.append("badge flag %s: %s" % (hex(BADGE), badge))
        self.log.append("FLAG_DEFEATED_MOSSDEEP_GYM: %s"
                        % (p.ask(cmd="emerald_dev_flag", id=GYM_DEFEAT).get("value"),))
        self.log.append("party after: %s" % (party_levels(p),))
        self.log.append("position after: %s, scene %s"
                        % (here(p), p.status().get("scene")))
        say("badge", badge, "gym defeat",
            p.ask(cmd="emerald_dev_flag", id=GYM_DEFEAT).get("value"))
        if badge:
            Checkpoints(conn=S(p)).save("mossdeep-ear-cleared",
                                        note="Tate and Liza beaten, walked from the door")
            self.log.append("checkpoint saved: mossdeep-ear-cleared")
            say("checkpoint saved: mossdeep-ear-cleared")
        return bool(badge)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--budget", type=int, default=240)
    ap.add_argument("--leaders", action="store_true")
    args = ap.parse_args()
    walk = Walk()

    def bail(signum, _frame):
        walk.log.append("attempt stopped by the clock after %d steps" % walk.steps)
        walk.save_state()
        say("stopped by the clock")
        os._exit(2)

    signal.signal(signal.SIGALRM, bail)
    signal.alarm(args.budget)
    walk.begin()
    if args.leaders:
        walk.leaders()
    else:
        walk.run(time.time() + args.budget - 20)
    signal.alarm(0)
    walk.save_state()
    walk.log.fh.close()


if __name__ == "__main__":
    main()
