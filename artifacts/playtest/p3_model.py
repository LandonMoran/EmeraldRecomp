"""Room 3 door-state model, parsed from the room's own scripts.inc."""
import re, struct
from collections import deque

W, H = 15, 22
ROOT = 'third_party/pokeemerald/'
LAYOUT = ROOT + 'data/layouts/Route110_TrickHousePuzzle3/map.bin'


def base_grid():
    bl = struct.unpack('<%dh' % (W * H), open(LAYOUT, 'rb').read())
    return {(i % W, i // W): (0 if (bl[i] >> 10) & 3 == 0 else 1) for i in range(W * H)}


def parse_state(name):
    """Tiles written by SetDoorsState0/1: {(x,y): passable}."""
    src = open(ROOT + 'data/maps/Route110_TrickHousePuzzle3/scripts.inc').read()
    m = re.search(r'%s::\n(.*?)\n\treturn' % name, src, re.S)
    out = {}
    for line in m.group(1).splitlines():
        mm = re.search(r'setmetatile\s+(\d+),\s*(\d+),\s*\w+,\s*(TRUE|FALSE)', line)
        if mm:
            out[(int(mm.group(1)), int(mm.group(2)))] = 0 if mm.group(3) == 'FALSE' else 1
    return out


BASE = base_grid()
D0 = parse_state('Route110_TrickHousePuzzle3_EventScript_SetDoorsState0')
D1 = parse_state('Route110_TrickHousePuzzle3_EventScript_SetDoorsState1')
STATES = []
for _d in (D0, D1):
    g = dict(BASE)
    g.update(_d)
    STATES.append(g)
PLATES = {(4, 14): 1, (3, 11): 2, (12, 5): 3, (8, 2): 4}   # VAR_TEMP_1..4
WARPS = {(0, 21), (1, 21), (13, 1)}
SCROLL = (0, 14)
GOALS = {(0, 13), (0, 15), (1, 14)}


def plan(start, state, used=frozenset(), blocked=frozenset()):
    s = (start, state, used)
    seen = {s}
    prev = {}
    q = deque([s])
    goal = None
    while q:
        (x, y), st, us = q.popleft()
        if (x, y) in GOALS:
            goal = ((x, y), st, us)
            break
        grid = STATES[st]
        for dx, dy, dd in ((0, -1, 'north'), (0, 1, 'south'), (1, 0, 'east'), (-1, 0, 'west')):
            t = (x + dx, y + dy)
            if not (0 <= t[0] < W and 0 <= t[1] < H) or t in WARPS or t in blocked:
                continue
            if grid.get(t, 1) != 0:
                continue
            nst, nus = st, us
            if t in PLATES and t not in us:
                nus = us | {t}
                nst = 1 - st
            ns = (t, nst, nus)
            if ns in seen:
                continue
            seen.add(ns)
            prev[ns] = (((x, y), st, us), dd)
            q.append(ns)
    if goal is None:
        return None
    path = []
    c = goal
    while c in prev:
        pm, dd = prev[c]
        path.append((dd, c[0], c[1], c[2]))
        c = pm
    return list(reversed(path))


if __name__ == '__main__':
    print('state0 door tiles', len(D0), 'state1', len(D1))
    p = plan((0, 21), 0, blocked={(7, 19), (4, 4), (10, 10), (1, 20), (2, 21)})
    print('route', None if p is None else len(p))
    if p:
        print('plates used in order:', [t for _, t, _, _ in p if t in PLATES])
        for i, (dd, t, st, us) in enumerate(p):
            if t in PLATES:
                print(f'  step {i}: {dd} -> {t}  (state {st}, used {sorted(us)})')
        print('  last:', p[-1])
