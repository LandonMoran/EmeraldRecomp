"""Learn a Trick House room's walkable graph from observed pad steps, per plate state.

The running game is the only authority on passability: the static layout has
refused steps on tiles the game allows. Each attempted pad step records one of

    ("move", tile)     landed on the adjacent tile
    ("warp", tile)     landed somewhere else (pad, panel, escalator)
    ("blocked", None)  refused

keyed by `(switch configuration, tile, direction)`. The four plates in a room flip
which links are live, so stepping on a plate is a *state transition*: the config
grows by that plate and the walk continues in the new state's edge set. Nothing is
re-probed because a refusal recorded in one configuration stays true for it.

Everything learned - per-config edges, the player's tile, the config, the step
count - is written to `learn_p<N>.json` after every step and resumed by the next
invocation, so a route longer than one command's time limit can finish.

    python3 artifacts/playtest/trick_learn.py --puzzle 7 --max-steps 300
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
RECOVER = (1, 20)          # one tile inside the door row, used to re-enter the room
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


def cfg_key(cfg):
    return ",".join(str(i) for i in sorted(cfg))


def edge_key(cfg, t, d):
    return f"{cfg_key(cfg)}|{t[0]},{t[1]},{d}"


class State:
    def __init__(self, path, puzzle):
        self.path = path
        self.puzzle = puzzle
        self.switches = [tuple(t) for t in tp.coord_tiles(puzzle)]
        self.data = {"puzzle": puzzle, "cur": None, "cfg": [], "edges": {},
                     "steps": 0, "var_before": None, "var_after": None,
                     "started": False, "warps": [], "logs": []}
        if os.path.exists(path):
            with open(path) as fh:
                self.data.update(json.load(fh))

    def save(self):
        with open(self.path, "w") as fh:
            json.dump(self.data, fh, indent=1)

    @property
    def cfg(self):
        return tuple(self.data["cfg"])

    def note_switch(self, landed):
        """A plate underfoot flips the room: register it in the config."""
        t = tuple(landed)
        if t in self.switches:
            idx = self.switches.index(t)
            cfg = set(self.data["cfg"])
            if idx not in cfg:
                cfg.add(idx)
                self.data["cfg"] = sorted(cfg)
                self.inherit_edges()
                self.save()
                say(f"  plate {t} -> config {cfg_key(self.cfg)}")

    def inherit_edges(self):
        """Carry known walk links into the new plate state as provisional edges.

        A plate rewires the room, so a refusal from another configuration means
        nothing here - but a tile that was walkable is almost always walkable, and
        without that assumption the walker would have to rediscover the whole room
        from the plate it is standing on. Links are copied as provisional and any
        step that disagrees overwrites them with what the game did.
        """
        edges = self.data["edges"]
        here = cfg_key(self.cfg)
        for key, (kind, dest) in list(edges.items()):
            cfgpart, rest = key.split("|")
            if cfgpart == here or kind != "move":
                continue
            nkey = f"{here}|{rest}"
            if nkey not in edges:
                edges[nkey] = ["move", dest]

    def known(self, t, d):
        return edge_key(self.cfg, t, d) in self.data["edges"]


def untried(st, t):
    return [d for d in DIRS if not st.known(t, d)]


def path_to_frontier(st, start):
    """BFS over the current config's edges to a tile with an untried direction."""
    seen = {tuple(start)}
    q = deque([(tuple(start), [])])
    while q:
        node, path = q.popleft()
        if path and untried(st, node):
            return path
        for key, (kind, dest) in st.data["edges"].items():
            cfgpart, rest = key.split("|")
            if cfgpart != cfg_key(st.cfg) or kind == "blocked":
                continue
            x, y, _ = rest.split(",")
            if (int(x), int(y)) != node:
                continue
            nxt = tuple(dest)
            if nxt in seen:
                continue
            seen.add(nxt)
            q.append((nxt, path + [(rest.split(",")[2], nxt)]))
    return None


def step_and_record(p, st, d, want):
    here = list(st.data["cur"])
    key = edge_key(st.cfg, here, d)
    moved, o = p.step(d, settle=SETTLE)
    landed = [o["x"] - 7, o["y"] - 7]
    if p.scene() != "overworld":
        settle(p)
        landed = tile(p)
        st.data["cur"] = landed
        st.note_switch(landed)
        st.save()
        return landed, "scene"
    if not moved:
        p.confirm(30)
        p.frames(70)
        if p.scene() != "overworld":
            settle(p)
            landed = tile(p)
            st.data["cur"] = landed
            st.note_switch(landed)
            st.save()
            return landed, "scene"
        moved, o = p.step(d, settle=SETTLE)
        landed = [o["x"] - 7, o["y"] - 7]
    if moved:
        kind = "move" if landed == want else "warp"
        st.data["edges"][key] = [kind, landed]
        if kind == "warp":
            st.data["warps"].append([want, landed])
    else:
        st.data["edges"][key] = ["blocked", None]
        landed = tile(p)
    st.data["cur"] = landed
    st.data["steps"] += 1
    st.note_switch(landed)
    st.save()
    return landed, "move" if moved else "blocked"


def explore(p, st, max_steps):
    scroll = tp.SCROLL[st.puzzle]
    goals = {(scroll[0] + dx, scroll[1] + dy) for dx, dy in DIRS.values()}

    def h(t):
        return min(abs(t[0] - g[0]) + abs(t[1] - g[1]) for g in goals)

    for _ in range(max_steps):
        if p.map_name() != st.data.get("room"):
            say(f"  back into the room from {p.map_name()}")
            p.force_map(29, 2 + st.puzzle, RECOVER[0], RECOVER[1])
            p.ask(cmd="emerald_dev_free")
            p.frames(180)
            settle(p)
            st.data["cur"] = tile(p)
            st.data["cfg"] = []
            st.save()
        cur = list(st.data["cur"])
        if tuple(cur) in goals:
            return True
        free = [d for d in untried(st, cur)
                if (cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]) not in tp.EXITS]
        if free:
            d = min(free, key=lambda dd: h((cur[0] + DIRS[dd][0], cur[1] + DIRS[dd][1])))
            want = [cur[0] + DIRS[d][0], cur[1] + DIRS[d][1]]
            step_and_record(p, st, d, want)
            continue
        route = path_to_frontier(st, cur)
        if not route:
            return tuple(st.data["cur"]) in goals
        for d, want in route:
            landed, kind = step_and_record(p, st, d, list(want))
            if kind == "scene":
                break
            if tuple(landed) in goals:
                return True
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
        p.frames(160)
        drain(p, "scroll")
        if p.scene() != "overworld":
            settle(p)
    return p.ask(cmd="emerald_dev_var", id=tp.STATE[puzzle])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--puzzle", type=int, required=True)
    ap.add_argument("--max-steps", type=int, default=300)
    ap.add_argument("--fresh", action="store_true")
    args = ap.parse_args()
    n = args.puzzle
    path = os.path.join(HERE, f"learn_p{n}.json")
    if args.fresh and os.path.exists(path):
        os.remove(path)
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
        say(f"puzzle {n}: resume at {st.data['cur']} config {cfg_key(st.cfg)} "
            f"after {st.data['steps']} steps, {len(st.data['edges'])} edges")
        now = tile(p)
        if now != st.data["cur"]:
            say(f"  (player is at {now}, adopting it)")
            st.data["cur"] = now
            st.save()
    at = explore(p, st, args.max_steps)
    say(f"explored to {st.data['cur']} config {cfg_key(st.cfg)} after "
        f"{st.data['steps']} steps, {len(st.data['edges'])} edges, at-scroll {at}")
    if at:
        var = read_scroll(p, n)
        st.data["var_after"] = var.get("value")
        st.data["logs"].append({"var": var})
        st.save()
        say(f"VAR after {var}")
    else:
        say(f"VAR still {p.ask(cmd='emerald_dev_var', id=tp.STATE[n])['value']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
