"""Learn a Trick House room's walkable graph from observed pad steps, per room state.

The running game is the only authority on passability. Each attempted pad step
records one of

    ("move", tile)     landed on the adjacent tile
    ("warp", tile)     landed elsewhere (pad, panel, stair)
    ("blocked", None)  refused

keyed by `(state, tile, direction)`, where the state is what the room's own script
uses:

  * Puzzle 7 writes a single `VAR_TEMP_1`, so its state is the LAST plate pressed -
    none, or the index of the plate underfoot at (8,19), (0,14), (6,6), (9,7).
    Stepping on a plate replaces the state; it does not accumulate.
  * Puzzle 2 has four buttons that each open one shutter tile for good, and the
    shutters never close again, so its state is the SET of buttons pressed so far.

Exploration closes the whole reachable `(tile, state)` space: a state is finished
only when every pad direction from every tile reachable in it has a recorded
outcome. Everything is written to `learn_p<N>.json` after each step and resumed by
the next invocation, so a long closure can run across several commands.

    python3 artifacts/playtest/trick_learn.py --puzzle 7 --max-steps 400
"""

import argparse
import json
import os
import sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import trick_plan as tp  # noqa: E402
from maps import DIRS  # noqa: E402
from pad import Pad  # noqa: E402

REPORT = os.path.join(HERE, "reports", "trick-house-sweep.txt")
ENTRANCE = (0, 21)
RECOVER = (1, 20)
SETTLE = 25

# how a room's plate/button state is carried
LAST_PLATE = {7: True, 8: True}      # last plate pressed (single room var)
SET_OF_BUTTONS = {2: True}           # each button opens one shutter for good
# Puzzle 2 under an order/attempt-aware key: the sequence of button presses since the
# room was last loaded, because the room's own map load resets its shutter metatiles
# and because a set cannot express "press order matters" or "a reset happened".
ORDERED_PRESSES = {2: True}
PRESS_CAP = 6                        # lifted; saturation is measured, not assumed


def tile(p):
    o = p.obj()
    return [o["x"] - 7, o["y"] - 7]


def say(*a):
    print(*a, flush=True)


def drain(p, tag):
    for fr, text in p.words():
        say(f"  [{tag} f{fr}] {text}")


def settle(p, limit=50):
    n = 0
    while n < limit and p.scene() != "overworld":
        if p.scene() in ("party", "menu", "summary", "bag"):
            p.cancel(10)
            p.frames(55)
        else:
            p.confirm(28)
            p.frames(65)
        n += 1
    return n


class Room:
    def __init__(self, puzzle, path):
        self.puzzle = puzzle
        self.path = path
        self.switches = [tuple(t) for t in tp.coord_tiles(puzzle)]
        self.last_plate = LAST_PLATE.get(puzzle, False)
        self.ordered = ORDERED_PRESSES.get(puzzle, False)
        self.acts = puzzle in (2, 7, 8)
        self.data = {"puzzle": puzzle, "cur": None, "state": None, "edges": {},
                     "steps": 0, "started": False, "var_before": None,
                     "var_after": None, "closed": False, "warps": [], "scroll": []}
        if os.path.exists(path):
            with open(path) as fh:
                self.data.update(json.load(fh))
        if self.ordered:
            # A press recorded as a refusal by the old door check was never confirmed
            # by re-observation, so drop it and let the press be measured again.
            stale = [k for k, v in self.data["edges"].items()
                     if ",act" in k and isinstance(v, list) and v[0] == "blocked"]
            for k in stale:
                del self.data["edges"][k]
            if stale:
                say(f"  dropped {len(stale)} unconfirmed press refusals")
                self.data["closed"] = False
                self.save()
        if self.ordered and self.switches:
            # Arrivals on a button are kept - they are the only path into the pressed
            # state - and the resulting ordered state is re-observed by the push
            # action instead of assumed from the arrival.
            pass

    def save(self):
        with open(self.path, "w") as fh:
            json.dump(self.data, fh, indent=1)

    # ── state ─────────────────────────────────────────────────────────────
    def state_for(self, state, landed):
        """The room state after arriving on `landed` from `state`."""
        t = tuple(landed)
        if t not in self.switches:
            return state
        idx = self.switches.index(t)
        if self.last_plate:
            return idx
        if self.ordered:
            seq = list(state) if isinstance(state, list) else []
            if len(seq) < PRESS_CAP:
                seq.append(idx)
            return seq
        held = set(state) if isinstance(state, list) else set()
        held.add(idx)
        return sorted(held)

    @staticmethod
    def skey(state):
        if state is None:
            return "-"
        if isinstance(state, list):
            return ",".join(str(i) for i in state) if state else "-"
        return str(state)

    def ekey(self, state, t, d):
        return f"{self.skey(state)}|{t[0]},{t[1]},{d}"

    def known(self, state, t, d):
        return self.ekey(state, t, d) in self.data["edges"]

    def outcomes(self):
        return sum(1 for v in self.data["edges"].values() if v[0] == "blocked"), \
               sum(1 for v in self.data["edges"].values() if v[0] == "move"), \
               sum(1 for v in self.data["edges"].values() if v[0] == "warp")


def map_ids(p):
    """map_name() answers the string "[29, 4]", not a list, so parse it: comparing or
    indexing the raw reply is what made every press look like it left the room."""
    mp = p.map_name()
    if isinstance(mp, str):
        import re
        nums = re.findall(r"-?\d+", mp)
        return [int(nums[0]), int(nums[1])] if len(nums) >= 2 else [-1, -1]
    return list(mp)


def in_room(p, room, cur):
    """Decide whether the player is still in the room by re-observing after the scene
    settles. A read taken during a message, a fade or a script frame can name another
    map, so a single early read is never treated as having left."""
    mp = map_ids(p)
    if mp[0] == 29:
        return cur, False, mp
    if p.scene() != "overworld":
        settle(p)
    p.frames(90)
    mp = map_ids(p)
    if mp[0] == 29:
        return cur, False, mp
    settle(p)
    p.frames(90)
    mp = map_ids(p)
    if mp[0] == 29:
        return cur, False, mp
    # genuinely elsewhere: undo it and record a refusal for that action
    p.force_map(29, 2 + room.puzzle, cur[0], cur[1])
    p.frames(90)
    settle(p)
    if room.data["state"]:
        room.data["state"] = []
        say("  room reloaded -> press sequence reset")
        room.save()
    return cur, True, mp


def node_untried(room, node):
    x, y, state = node
    dirs = [d for d in DIRS if not room.known(state, (x, y), d)]
    # Puzzle 7's statues, trainers and signs are objects the room puts in front of
    # the player. Pressing A on them is an action that can change the room, so it is
    # probed once per (tile, state) after the four directions, and recorded like a
    # plate rather than assumed irrelevant.
    if not dirs and room.acts:
        # an A press only reaches the object in front of the player, so each
        # facing is its own action: (tile, facing, state)
        dirs = [f"act{dd}" for dd in DIRS
                if not room.known(state, (x, y), f"act{dd}")]
    if room.ordered:
        # A press that lands on a button again yields a NEW ordered state, so it is
        # a frontier action even though the move in that direction was already taken:
        # keyed as (state, tile, push<dir>) so the outcome is recorded, not assumed.
        pushes = [f"push{dd}" for dd in DIRS
                  if (x + DIRS[dd][0], y + DIRS[dd][1]) in set(room.switches)
                  and not room.known(state, (x, y), f"push{dd}")]
        dirs = pushes + dirs
    return dirs


def next_frontier(room, start):
    """BFS over already-known transitions to the nearest node with an untried dir."""
    x0, y0, s0 = start
    seen = {(x0, y0, room.skey(s0))}
    q = deque([((x0, y0, s0), [])])
    while q:
        node, path = q.popleft()
        if path and node_untried(room, node):
            return path
        x, y, state = node
        for key, val in room.data["edges"].items():
            kind, dest = val[0], val[1]
            spart, rest = key.split("|")
            if spart != room.skey(state) or kind == "blocked":
                continue
            ex, ey, d = rest.split(",")
            if (int(ex), int(ey)) != (x, y):
                continue
            nxt_t = tuple(dest)
            nxt_state = room.state_for(state, nxt_t)
            tag = (nxt_t[0], nxt_t[1], room.skey(nxt_state))
            if tag in seen:
                continue
            seen.add(tag)
            q.append(((nxt_t[0], nxt_t[1], nxt_state), path + [(d, nxt_t, nxt_state)]))
    return None


def press_a(p, room, action="actN"):
    """Face a direction, press A, record the transition, and re-open the current
    state's refusals: an aimed interaction can change the room without moving."""
    cur = room.data["cur"]
    state = room.data["state"]
    facing = action[3:] if action.startswith("act") else None
    key = room.ekey(state, cur, action)
    if facing:
        p.action(facing, 12)
        p.frames(24)
    p.confirm(26)
    p.frames(80)
    drain(p, "act")
    if p.scene() != "overworld":
        settle(p)
    # the press outcome is the tile and map re-observed after the scene settled
    mp = map_ids(p)
    landed = tile(p)
    if mp[0] != 29:
        landed, left, mp = in_room(p, room, cur)
        left = True if landed == cur and mp[0] != 29 else False
    else:
        left = False
    if left:
        room.data["edges"][key] = ["blocked", None]
        say(f"  A{facing} at {cur} exited the room -> refusal (map {mp})")
        room.data["steps"] += 1
        room.save()
        return cur
    room.data["edges"][key] = ["act", landed]
    dropped = [k for k, v in room.data["edges"].items()
               if v[0] == "blocked" and k.split("|")[0] == room.skey(state)]
    for k in dropped:
        del room.data["edges"][k]
    if landed != cur:
        room.data["warps"].append([cur, landed])
    room.data["cur"] = landed
    room.data["state"] = room.state_for(state, landed)
    room.data["steps"] += 1
    room.data["acts"] = room.data.get("acts", 0) + 1
    room.save()
    say(f"  A{facing or ''} at {cur} ({len(dropped)} refusals re-opened)")
    return landed


def step_and_record(p, room, d, want):
    if d.startswith("act"):
        return press_a(p, room, d), "act"
    if d.startswith("push"):
        real = d[4:]
        cur = room.data["cur"]
        state = room.data["state"]
        key = room.ekey(state, cur, d)
        moved, o = p.step(real, settle=SETTLE)
        landed = [o["x"] - 7, o["y"] - 7] if moved else cur
        nxt = room.state_for(state, landed)
        room.data["edges"][key] = ["move" if moved else "blocked",
                                  landed if moved else None, room.skey(nxt)]
        room.data["cur"] = landed
        room.data["state"] = nxt
        room.data["steps"] += 1
        room.save()
        say(f"  push{real} {cur} -> {landed} state {room.skey(nxt)}")
        return landed, "move" if moved else "blocked"
    cur = room.data["cur"]
    state = room.data["state"]
    key = room.ekey(state, cur, d)
    moved, o = p.step(d, settle=SETTLE)
    landed = [o["x"] - 7, o["y"] - 7]
    if p.scene() != "overworld":
        settle(p)
        landed = tile(p)
        room.data["cur"] = landed
        room.data["state"] = room.state_for(state, landed)
        room.save()
        return landed, "scene"
    if not moved:
        p.confirm(28)
        p.frames(65)
        if p.scene() != "overworld":
            settle(p)
            landed = tile(p)
            room.data["cur"] = landed
            room.data["state"] = room.state_for(state, landed)
            room.save()
            return landed, "scene"
        moved, o = p.step(d, settle=SETTLE)
        landed = [o["x"] - 7, o["y"] - 7]
    if moved:
        kind = "move" if landed == want else "warp"
        room.data["edges"][key] = [kind, landed]
        if kind == "warp":
            room.data["warps"].append([want, landed])
    else:
        room.data["edges"][key] = ["blocked", None]
        landed = tile(p)
    room.data["cur"] = landed
    room.data["state"] = room.state_for(state, landed)
    room.data["steps"] += 1
    room.save()
    return landed, "move" if moved else "blocked"


def explore(p, room, max_steps):
    scroll = tp.SCROLL[room.puzzle]
    goals = {(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()}

    def h(t):
        return min(abs(t[0] - g[0]) + abs(t[1] - g[1]) for g in goals)

    last_edges, stall = len(room.data["edges"]), 0
    for _ in range(max_steps):
        if len(room.data["edges"]) != last_edges:
            last_edges, stall = len(room.data["edges"]), 0
        else:
            stall += 1
            if stall > 260:
                say(f"  no new edge in {stall} steps: the graph is not expanding")
                return tuple(room.data["cur"]) in goals, "stalled"
        if map_ids(p) != room.data.get("room"):
            say(f"  back into the room from {p.map_name()}")
            p.force_map(29, 2 + room.puzzle, RECOVER[0], RECOVER[1])
            p.ask(cmd="emerald_dev_free")
            p.frames(170)
            settle(p)
            room.data["cur"] = tile(p)
            room.data["state"] = None if room.last_plate else []
            room.save()
        cur = list(room.data["cur"])
        state = room.data["state"]
        if tuple(cur) in goals:
            return True, False
        free = [d for d in node_untried(room, (cur[0], cur[1], state))
                if d.startswith(("act", "push")) or
                (cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]) not in tp.EXITS]
        if free and all(f.startswith(("act", "push")) for f in free):
            step_and_record(p, room, free[0], cur)
            continue
        if free:
            free = [f for f in free if not f.startswith(("act", "push"))]
        if free:
            d = min(free, key=lambda dd: h((cur[0] + DIRS[dd][0], cur[1] + DIRS[dd][1])))
            step_and_record(p, room, d, [cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]])
            continue
        route = next_frontier(room, (cur[0], cur[1], state))
        if not route:
            # Standing where every recorded action stays on this tile means the walk
            # cannot reach the rest of the graph; the room's own entrance is the
            # connected tile, so re-enter there instead of calling the space closed.
            outs = [k for k, v in room.data["edges"].items()
                    if k.split("|")[0] == room.skey(state)
                    and k.split("|")[1].startswith(f"{cur[0]},{cur[1]},")
                    and v[0] in ("move", "warp") and v[1] and v[1] != list(cur)]
            if not outs:
                say(f"  {cur} is a dead end in state {room.skey(state)}: re-entering")
                p.force_map(29, 2 + room.puzzle, 0, 21)
                p.frames(120)
                room.data["cur"] = tile(p)
                room.data["state"] = []
                room.data["reentries"] = room.data.get("reentries", 0) + 1
                room.save()
                say(f"  re-entered at {room.data['cur']}")
                continue
            return tuple(room.data["cur"]) in goals, True
        for d, want, nxt_state in route:
            landed, kind = step_and_record(p, room, d, list(want))
            if kind == "scene":
                break
            if tuple(landed) in goals:
                return True, False
    return False, False


def read_scroll(p, puzzle):
    scroll = tp.SCROLL[puzzle]
    here = tile(p)
    dx, dy = scroll[0] - here[0], scroll[1] - here[1]
    d = ("right" if dx > 0 else "left") if dx else ("down" if dy > 0 else "up")
    p.action(d, 20)
    p.frames(60)
    for _ in range(4):
        p.confirm(30)
        p.frames(170)
        drain(p, "scroll")
        if p.scene() != "overworld":
            settle(p)
    return p.ask(cmd="emerald_dev_var", id=tp.STATE[puzzle])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    ap.add_argument("--max-steps", type=int, default=400)
    ap.add_argument("--fresh", action="store_true")
    args = ap.parse_args()
    n = args.puzzle
    path = os.path.join(HERE, f"learn_p{n}.json")
    if args.fresh and os.path.exists(path):
        os.remove(path)
    room = Room(n, path)
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    if not room.data["started"]:
        room.data["started"] = True
        room.data["var_before"] = p.ask(cmd="emerald_dev_var", id=tp.STATE[n])["value"]
        p.force_map(29, 2 + n, ENTRANCE[0], ENTRANCE[1])
        p.ask(cmd="emerald_dev_free")
        p.frames(190)
        settle(p)
        room.data["cur"] = tile(p)
        room.data["state"] = None if room.last_plate else []
        room.data["room"] = map_ids(p)
        room.save()
        say(f"puzzle {n}: start at {room.data['cur']} state {room.skey(room.data['state'])}, "
            f"VAR before {room.data['var_before']}")
    else:
        say(f"puzzle {n}: resume at {room.data['cur']} state "
            f"{room.skey(room.data['state'])} after {room.data['steps']} steps, "
            f"{len(room.data['edges'])} edges")
        now = tile(p)
        if now != room.data["cur"]:
            say(f"  (player is at {now}, adopting it)")
            room.data["cur"] = now
            room.save()
    at, closed = explore(p, room, args.max_steps)
    blocked, moves, warps = room.outcomes()
    say(f"explored to {room.data['cur']} state {room.skey(room.data['state'])} after "
        f"{room.data['steps']} steps: {len(room.data['edges'])} edges "
        f"({moves} moves, {warps} warps, {blocked} refusals), at-scroll {at}, closed {closed}")
    if at:
        var = read_scroll(p, n)
        room.data["var_after"] = var.get("value")
        room.data["scroll"].append(var)
        room.save()
        say(f"VAR after {var}")
    else:
        room.data["closed"] = closed
        room.save()
        say(f"VAR still {p.ask(cmd='emerald_dev_var', id=tp.STATE[n])['value']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
