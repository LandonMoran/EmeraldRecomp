"""Room 8: warp-panel field. Learn each panel's landing tile, then search.

The layout only says which tiles are panels; it does not say where they send
you, so the walker records (tile, direction) -> landing tile as it goes and
re-plans from what it has actually observed.
"""
import json, sys
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

GOAL = (4, 21)          # beside the scroll sign at (3,21)
LOG = 'artifacts/playtest/p8_edges.json'
p = Pad()


def pos():
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def go(d, settle=92):
    if p.scene() == "battle":
        fight(p, limit=250)
    p.action(d, 8)
    p.frames(settle)
    if pos() == cur:
        for _ in range(3):
            p.confirm(45)
            p.frames(50)


edges = {}
try:
    edges = {(k[0], k[1]): tuple(v) for k, v in json.load(open(LOG)).items()}
except Exception:
    edges = {}

cur = pos()
print("start", cur, "known edges", len(edges), flush=True)
steps = 0
while steps < 320:
    if pos() == GOAL:
        break
    cur = pos()
    moved = False
    for d in ("north", "south", "east", "west"):
        if (cur, d) in edges:
            continue
        steps += 1
        go(d)
        nxt = pos()
        edges[(cur, d)] = nxt
        print(f"  {steps}: {cur} {d} -> {nxt}", flush=True)
        moved = True
        break
    if moved:
        if steps % 10 == 0:
            json.dump({f"{k[0]},{k[1]}": list(v) for k, v in edges.items()}, open(LOG, 'w'))
        continue
    # every direction from here is known: walk the graph towards the goal
    from collections import deque
    q = deque([cur]); prev = {cur: None}; goal = None
    while q:
        t = q.popleft()
        if t == GOAL:
            goal = t
            break
        for d in ("north", "south", "east", "west"):
            nt = edges.get((t, d))
            if nt is None or nt in prev:
                continue
            prev[nt] = (t, d)
            q.append(nt)
    if goal is None:
        print("goal unreachable with learned edges; stuck at", cur, flush=True)
        break
    path = []
    c = goal
    while prev[c] is not None:
        pt, d = prev[c]
        path.append(d)
        c = pt
    for d in reversed(path):
        steps += 1
        go(d)
    print("walked known path to", pos(), flush=True)

json.dump({f"{k[0]},{k[1]}": list(v) for k, v in edges.items()}, open(LOG, 'w'))
print("final", pos(), "steps", steps, "edges", len(edges), flush=True)
if pos() == GOAL:
    p.action("west", 8); p.frames(26); p.confirm(26); p.frames(140)
    for fr, t in p.words(): print(f"f{fr}] {t}", flush=True)
    print("VAR 0x40B2", p.ask(cmd="emerald_dev_var", id=0x40B2)["value"], flush=True)
