"""Room 8: learn (tile, direction) -> landing on the slippery floor, then walk.

The floor is MB_TRICK_HOUSE_PUZZLE_8_FLOOR (slippery: it carries you until
something stops you) plus arrow warps, so a press issued while still sliding is
lost. Every press therefore waits until the player has been on the same tile for
three samples before it is sent, and the landing is measured afterwards.
"""
import json, sys
from collections import deque
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

GOAL = (4, 21)
LOG = 'artifacts/playtest/p8_edges.json'
DIRS = ("north", "south", "east", "west")
WARPS = {(1, 21), (13, 1), (0, 21)}
p = Pad()


def pos():
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def stable():
    last = pos()
    same = 0
    for _ in range(12):
        p.frames(16)
        now = pos()
        same = same + 1 if now == last else 0
        last = now
        if same >= 3:
            return last
    return last


def press(d):
    if p.scene() == "battle":
        fight(p, limit=250)
    p.action(d, 8)
    p.frames(30)
    t = stable()
    if t == pos_before[0]:
        for _ in range(2):
            p.confirm(45)
            p.frames(50)
            t = stable()
    return t


edges = {}
try:
    edges = {(k.split(',')[0], k.split(',')[1]): tuple(v) for k, v in json.load(open(LOG)).items()}
except Exception:
    pass


def save():
    json.dump({f"{k[0]},{k[1]}": list(v) for k, v in edges.items()}, open(LOG, 'w'))


def route(targets):
    cur = pos()
    q = deque([cur]); prev = {cur: None}
    while q:
        t = q.popleft()
        if t in targets and t != cur:
            path = []
            c = t
            while prev[c] is not None:
                pt, d = prev[c]
                path.append((d, c))
                c = pt
            return list(reversed(path))
        for d in DIRS:
            nt = edges.get((t, d))
            if nt is None or nt in prev:
                continue
            prev[nt] = (t, d)
            q.append(nt)
    return None


pos_before = [pos()]
print("start", pos(), "edges", len(edges), flush=True)
steps = 0
while steps < 260:
    cur = stable()
    pos_before[0] = cur
    if cur == GOAL:
        break
    unknown = [d for d in DIRS if (cur, d) not in edges]
    if unknown:
        d = unknown[0]
        steps += 1
        land = press(d)
        if land in WARPS:
            land = cur
        edges[(cur, d)] = land
        print(f"{steps}: {cur} {d} -> {land}", flush=True)
        if steps % 4 == 0:
            save()
        continue
    frontier = {t for (t, d) in edges if sum(1 for (tt, _) in edges if tt == t) < 4}
    path = route(frontier)
    if path is None:
        print("no frontier; stop", cur, flush=True)
        break
    ok = True
    for d, tgt in path:
        steps += 1
        pos_before[0] = stable()
        land = press(d)
        if land != tgt:
            edges[(pos_before[0], d)] = land
            print(f"{steps}: relearn {pos_before[0]} {d} -> {land} (expected {tgt})", flush=True)
            ok = False
            break
    if ok:
        print(f"{steps}: reached frontier {pos()}", flush=True)
    save()

save()
print("final", pos(), "steps", steps, "edges", len(edges), flush=True)
if pos() == GOAL:
    p.action("west", 8); p.frames(26); p.confirm(26); p.frames(140)
    for fr, t in p.words(): print(f"f{fr}] {t}", flush=True)
    print("VAR 0x40B2", p.ask(cmd="emerald_dev_var", id=0x40B2)["value"], flush=True)
