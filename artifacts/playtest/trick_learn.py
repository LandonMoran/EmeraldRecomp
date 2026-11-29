"""Learn a Trick House room's walkable graph from observed pad steps, resumably.

The static layout has refused steps on tiles the game allows, so the running game
is the only authority here. Each attempted pad step records exactly one outcome
for `(tile, direction)`:

    ("move", tile)     the step landed on the adjacent tile
    ("warp", tile)     the step landed elsewhere (pad, panel, escalator)
    ("blocked", None)  the step was refused

Everything learned - edges, refusals, the player's tile, the frontier - is written
to a JSON state file after every step, and the next invocation resumes from that
file without re-probing an edge it already recorded. That is what lets a route
longer than one command's time limit finish: each command continues where the
last one stopped.

Timing note: the pad itself is fast (70 fps emulated, ~0.4 s per step measured).
What made earlier runs crawl was handling a refusal with a long message wait; here
a refusal costs one extra press and a 30-frame settle.

    python3 artifacts/playtest/trick_learn.py --puzzle 7 [--max-steps 200]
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
# where a run re-enters if an exit warp takes it out: one tile inside the door row
RECOVER = (1, 20)
SETTLE = 30


def tile(p):
    o = p.obj()
    return [o["x"] - 7, o["y"] - 7]


def say(*a):
    print(*a, flush=True)


def drain(p, tag):
    for fr, text in p.words():
        say(f"  [{tag} f{fr}] {text}")


def settle(p, limit=60):
    n = 0
    while n < limit and p.scene() != "overworld":
        if p.scene() in ("party", "menu", "summary", "bag"):
            p.cancel(10)
            p.frames(60)
        else:
            p.confirm(30)
            p.frames(70)
        n += 1
    return n


def heuristic(t, goals):
    return min(abs(t[0] - g[0]) + abs(t[1] - g[1]) for g in goals)


def route_to_frontier(edges, cur):
    """Shortest known path from `cur` to a tile with an untried direction."""
    start = tuple(cur)
    seen = {start}
    q = deque([(start, [])])
    while q:
        node, path = q.popleft()
        if node != start and [d for d in DIRS if [node[0], node[1], d] not in
                              ([e[0], e[1], e[2]] for e in edges) and f"{node[0]},{node[1]},{d}" not in edges]:
            return path
        for key, (kind, dest) in edges.items():
            x, y, d = key.split(",")
            if (int(x), int(y)) != node or kind == "blocked":
                continue
            nxt = tuple(dest)
            if nxt in seen:
                continue
            seen.add(nxt)
            q.append((nxt, path + [(d, nxt)]))
    return None


class State:
    def __init__(self, path, puzzle):
        self.path = path
        self.puzzle = puzzle
        self.data = {"puzzle": puzzle, "cur": None, "edges": {}, "steps": 0,
                     "var_before": None, "var_after": None, "done": False,
                     "started": False, "scroll_seen": [], "warps": []}
        if os.path.exists(path):
            with open(path) as fh:
                self.data.update(json.load(fh))

    def save(self):
        with open(self.path, "w") as fh:
            json.dump(self.data, fh, indent=1)


def untried(edges, t):
    return [d for d in DIRS if f"{t[0]},{t[1]},{d}" not in edges]


def path_to_frontier(edges, start):
    seen = {tuple(start)}
    q = deque([(tuple(start), [])])
    while q:
        node, path = q.popleft()
        if path and untried(edges, node):
            return path
        for key, (kind, dest) in edges.items():
            x, y, d = key.split(",")
            if (int(x), int(y)) != node or kind == "blocked":
                continue
            nxt = tuple(dest)
            if nxt in seen:
                continue
            seen.add(nxt)
            q.append((nxt, path + [(d, nxt)]))
    return None


def maybe_switched(p, st, landed, kind):
    """A plate/switch rewires the room, so every refusal is provisional again.

    Puzzle 7's four coloured buttons swap which pad links are live; a tile that
    refused a step in one switch state can open in another. When the walk lands
    on a switch tile, the blocked edges are dropped and re-probed, which is what
    lets the search see the room's second state instead of concluding the scroll
    is unreachable.
    """
    switches = {tuple(t) for t in tp.coord_tiles(st.puzzle)}
    if tuple(landed) not in switches:
        return
    edges = st.data["edges"]
    dropped = [k for k, v in edges.items() if v[0] == "blocked"]
    for k in dropped:
        del edges[k]
    st.data["switches"] = st.data.get("switches", 0) + 1
    st.save()
    say(f"  switch at {landed}: dropped {len(dropped)} refusals for re-probing")


def step_and_record(p, st, d, want):
    """One pad step; returns the tile the player is on afterwards."""
    edges = st.data["edges"]
    moved, o = p.step(d, settle=SETTLE)
    landed = [o["x"] - 7, o["y"] - 7]
    if p.scene() != "overworld":
        # a battle, script or menu took the step: re-observe, record nothing
        settle(p)
        landed = tile(p)
        st.data["cur"] = landed
        st.save()
        return landed, "scene"
    if not moved:
        # a refusal may be the room asking something (a rock, a doll); one press
        # is enough to tell, and the same step is tried once more
        p.confirm(30)
        p.frames(70)
        if p.scene() != "overworld":
            settle(p)
            landed = tile(p)
            st.data["cur"] = landed
            st.save()
            return landed, "scene"
        moved, o = p.step(d, settle=SETTLE)
        landed = [o["x"] - 7, o["y"] - 7]
    key = f"{want[0]},{want[1]},{d}"
    start_key = f"{st.data['cur'][0]},{st.data['cur'][1]},{d}"
    if moved:
        kind = "move" if landed == want else "warp"
        edges[start_key] = [kind, landed]
        if kind == "warp":
            st.data["warps"].append([want, landed])
    else:
        edges[start_key] = ["blocked", None]
        landed = tile(p)
    st.data["cur"] = landed
    st.data["steps"] += 1
    st.save()
    return landed, "move" if moved else "blocked"


def explore(p, st, max_steps):
    scroll = tp.SCROLL[st.puzzle]
    goals = {(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()}
    edges = st.data["edges"]
    for _ in range(max_steps):
        if p.map_name() != st.data.get("room"):
            # an exit took us out; walk back in and keep going with the map we
            # already have (force_map is the same warp the door performs)
            say(f"  back into the room from {p.map_name()}")
            p.force_map(29, 2 + st.puzzle, RECOVER[0], RECOVER[1])
            p.ask(cmd="emerald_dev_free")
            p.frames(180)
            settle(p)
            st.data["cur"] = tile(p)
            st.save()
        cur = list(st.data["cur"])
        if tuple(cur) in goals:
            return True
        free = [d for d in untried(edges, cur)
                if (cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]) not in tp.EXITS]
        if free:
            d = min(free, key=lambda dd: heuristic(
                (cur[0] + DIRS[dd][0], cur[1] + DIRS[dd][1]), goals))
            want = [cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]]
        else:
            route = path_to_frontier(edges, cur)
            if not route:
                return False
            for d, want in route:
                landed, kind = step_and_record(p, st, d, list(want))
                if kind == "scene":
                    break
                if tuple(landed) in goals:
                    return True
            continue
        landed, kind = step_and_record(p, st, d, want)
        maybe_switched(p, st, landed, kind)
    return tuple(st.data["cur"]) in goals


def read_scroll(p, puzzle):
    scroll = tp.SCROLL[puzzle]
    here = tile(p)
    dx, dy = scroll[0] - here[0], scroll[1] - here[1]
    d = ("right" if dx > 0 else "left") if dx else ("down" if dy > 0 else "up")
    p.action(d, 20)
    p.frames(60)
    for _ in range(4):
        p.confirm(30)
        p.frames(140)
        drain(p, "scroll")
        if p.scene() != "overworld":
            settle(p)
    return p.ask(cmd="emerald_dev_var", id=tp.STATE[puzzle])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    ap.add_argument("--max-steps", type=int, default=200)
    args = ap.parse_args()
    n = args.puzzle
    path = os.path.join(HERE, f"learn_p{n}.json")
    st = State(path, n)
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    if not st.data["started"]:
        st.data["started"] = True
        st.data["var_before"] = p.ask(cmd="emerald_dev_var", id=tp.STATE[n])["value"]
        p.force_map(29, 2 + n, ENTRANCE[0], ENTRANCE[1])
        p.ask(cmd="emerald_dev_free")
        p.frames(200)
        settle(p)
        st.data["cur"] = tile(p)
        st.data["room"] = p.map_name()
        st.save()
        say(f"puzzle {n}: start at {st.data['cur']}, VAR before {st.data['var_before']}")
    else:
        say(f"puzzle {n}: resume at {st.data['cur']} after {st.data['steps']} steps, "
            f"{len(st.data['edges'])} edges")
        now = tile(p)
        if now != st.data["cur"]:
            say(f"  (player is at {now}, adopting it)")
            st.data["cur"] = now
            st.save()
    at = explore(p, st, args.max_steps)
    say(f"explored to {st.data['cur']} after {st.data['steps']} steps, "
        f"{len(st.data['edges'])} edges, at-scroll {at}")
    if at:
        var = read_scroll(p, n)
        st.data["var_after"] = var.get("value")
        st.data["scroll_seen"].append(var)
        st.save()
        say(f"VAR after {var}")
    else:
        say(f"VAR still {p.ask(cmd='emerald_dev_var', id=tp.STATE[n])['value']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
