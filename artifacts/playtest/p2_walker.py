"""Puzzle 2 walker: plan from the layout blocks, walk with the pad only.

Rules this file exists to enforce (they are the fixes for the last attempt):
  * a refused step is a *pending encounter or script*, never blocked terrain:
    press A, fight if a battle starts, then retry the same step;
  * object_events from p.objects() are part of the plan, so trainers are not
    walked into - they are talked to or fought;
  * START is never pressed (it opens the party menu and made things worse).
"""
import json, struct, sys
from collections import deque
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

W, H = 15, 22
BL = struct.unpack('<%dh' % (W * H),
                   open('third_party/pokeemerald/data/layouts/Route110_TrickHousePuzzle2/map.bin', 'rb').read())
STAT = {(i % W, i // W): (0 if (BL[i] >> 10) & 3 == 0 else 1) for i in range(W * H)}
WARPS = {(0, 21), (1, 21), (13, 1)}
BTN = {(11, 12): (1, 13), (0, 4): (5, 6), (14, 5): (7, 15), (7, 11): (14, 12)}
BUTTONS = [(11, 12), (0, 4), (14, 5), (7, 11)]
GOALS = {(14, 13), (13, 14), (15, 14), (14, 15)}
SCROLL = (14, 14)

p = Pad()


def pos():
    o = p.obj()
    return (o["x"] - 7, o["y"] - 7)


def temps():
    return [p.ask(cmd="emerald_dev_var", id=0x4001 + k)["value"] for k in range(4)]


def doors_open():
    t = temps()
    return frozenset(BTN[b] for i, b in enumerate(BUTTONS) if t[i])


def obstacles():
    me = pos()
    return {(x, y) for _, x, y in p.objects(limit=24) if (x, y) != me}


def plan(goal_set):
    blocked = obstacles()
    start = (pos(), frozenset())
    seen = {start}
    prev = {}
    q = deque([start])
    goal = None
    while q:
        (x, y), op = q.popleft()
        if (x, y) in goal_set:
            goal = ((x, y), op)
            break
        for dx, dy, dd in ((0, -1, 'north'), (0, 1, 'south'), (1, 0, 'east'), (-1, 0, 'west')):
            t = (x + dx, y + dy)
            if not (0 <= t[0] < W and 0 <= t[1] < H) or t in WARPS or t in blocked:
                continue
            if STAT[t] != 0 and t not in op:
                continue
            no = set(op)
            if t in BTN:
                no.add(BTN[t])
            st = (t, frozenset(no))
            if st in seen:
                continue
            seen.add(st)
            prev[st] = (((x, y), op), dd)
            q.append(st)
    if goal is None:
        return None
    path = []
    cur = goal
    while cur in prev:
        pm, dd = prev[cur]
        path.append((dd, cur[0]))
        cur = pm
    return list(reversed(path))


def pending(depth=0):
    """A refused step is a pending encounter/script: press A and fight."""
    if depth > 4:
        return False
    sc = p.scene()
    if sc == "battle":
        n = fight(p, limit=250)
        print(f"    battle: {n} presses", flush=True)
        pending(depth + 1)
        return True
    p.confirm(45)
    p.frames(45)
    if p.scene() == "battle":
        return pending(depth + 1)
    return True


def step(d, tgt, tries=5):
    for i in range(tries):
        if pos() == tgt:
            return True
        cur = pos()
        p.action(d, 8)
        p.frames(62)
        if pos() == tgt:
            return True
        print(f"    refused {d} {cur}->{tgt} (try {i + 1})", flush=True)
        pending()
    return pos() == tgt


def walk(path, label):
    for i, (d, tgt) in enumerate(path):
        tgt = tuple(tgt)
        if not step(d, tgt):
            print(f"  {label}: stopped at {pos()} wanting {tgt}", flush=True)
            return False
        if i % 25 == 24:
            print(f"  {label}: {i + 1}/{len(path)} at {pos()}", flush=True)
    return True


def main():
    p.force_map(29, 4, 0, 21)              # fresh room: MAP_SCRIPT_ON_TRANSITION zeroes VAR_TEMP
    p.frames(170)
    t0 = temps()
    print(f"entry {pos()} temps {t0} doors {sorted(doors_open())}", flush=True)
    if any(t0):
        print("VAR_TEMP not zero after entry - buttons cannot fire", flush=True)
        return
    for idx, btn in enumerate(BUTTONS):
        path = plan({btn})
        if path is None:
            print(f"no plan to button {btn} (obstacles {sorted(obstacles())})", flush=True)
            return
        print(f"button {btn}: {len(path)} steps", flush=True)
        if not walk(path, f"btn{idx + 1}"):
            return
        t = temps()
        print(f"  on {pos()} temps {t}", flush=True)
        if t[idx] != 1:
            print(f"  button {btn} did not fire", flush=True)
            return
    after_buttons = temps()
    path = plan(GOALS)
    if path is None:
        print(f"no plan to the scroll; temps {after_buttons} obstacles {sorted(obstacles())}", flush=True)
        return
    print(f"to scroll: {len(path)} steps", flush=True)
    if not walk(path, "scroll"):
        return
    x, y = pos()
    face = {(14, 13): 'south', (14, 15): 'north', (13, 14): 'east', (15, 14): 'west'}[x, y]
    p.action(face, 8)
    p.frames(26)
    p.confirm(26)
    p.frames(140)
    for fr, t in p.words():
        print(f"f{fr}] {t}", flush=True)
    print("VAR 0x40AC", p.ask(cmd="emerald_dev_var", id=0x40AC)["value"], flush=True)


main()
