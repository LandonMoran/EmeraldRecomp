"""Room 8: learn the warp-panel graph by exploring unknown edges.

Each (tile, direction) is measured once and remembered; when the goal is not
reachable with what is known, the walker heads for the nearest tile that still
has an untested direction.
"""
import json, sys
from collections import deque
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

GOAL = (4, 21)
LOG = 'artifacts/playtest/p8_edges.json'
DIRS = ("north", "south", "east", "west")
p = Pad()


def pos():
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def press(d, settle=96):
    if p.scene() == "battle":
        fight(p, limit=250)
    p.action(d, 8)
    p.frames(settle)
    if pos() == before[0]:
        for _ in range(2):
            p.confirm(45)
            p.frames(50)


edges = {}
try:
    edges = {(k.split(',')[0], k.split(',')[1]): tuple(v) for k, v in json.load(open(LOG)).items()}
except Exception:
    pass


def save():
    json.dump({f"{k[0]},{k[1]}": list(v) for k, v in edges.items()}, open(LOG, 'w'))


def route_to(targets):
    """Shortest known-edge route from the current tile to any tile in targets."""
    cur = pos()
    q = deque([cur])
    prev = {cur: None}
    while q:
        t = q.popleft()
        if t in targets and t != cur:
            path = []
            c = t
            while prev[c] is not None:
                pt, d = prev[c]
                path.append(d)
                c = pt
            return list(reversed(path)), t
        for d in DIRS:
            nt = edges.get((t, d))
            if nt is None or nt in prev:
                continue
            prev[nt] = (t, d)
            q.append(nt)
    return None, None


steps = 0
before = [pos()]
print("start", pos(), "edges", len(edges), flush=True)
while steps < 420:
    cur = pos()
    if cur == GOAL:
        break
    unknown = [d for d in DIRS if (cur, d) not in edges]
    if unknown:
        d = unknown[0]
        steps += 1
        before[0] = cur
        press(d)
        nxt = pos()
        edges[(cur, d)] = nxt
        print(f"{steps}: {cur} {d} -> {nxt}", flush=True)
        if steps % 5 == 0:
            save()
        continue
    # everything here is known: go to the nearest tile with an untested direction
    frontier = {t for (t, d) in edges if len({dd for (tt, dd) in edges if tt == t}) < 4}
    path, target = route_to(frontier)
    if path is None:
        print("no frontier reachable; stop at", cur, flush=True)
        break
    for d in path:
        steps += 1
        before[0] = pos()
        press(d)
    print(f"{steps}: explored to {pos()} (frontier {target})", flush=True)
    save()

save()
print("final", pos(), "steps", steps, "edges", len(edges), flush=True)
if pos() == GOAL:
    p.action("west", 8); p.frames(26); p.confirm(26); p.frames(140)
    for fr, t in p.words(): print(f"f{fr}] {t}", flush=True)
    print("VAR 0x40B2", p.ask(cmd="emerald_dev_var", id=0x40B2)["value"], flush=True)
