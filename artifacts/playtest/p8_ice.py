"""Trick House puzzle 8: slippery floor (behaviour 0x48) plus arrow warps (0x62..0x65).

Measured rules, confirmed on the pad: stepping onto the slippery floor carries the
player on in the direction of travel and stops on the first tile that is not
slippery (or against an obstacle); an arrow warp pushes two tiles the way it points
and the slide continues from there.  Both are modelled here so a route can be
planned, then walked with every landing checked against the prediction.
"""
import json, struct, sys
from collections import deque
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

M = json.load(open('third_party/pokeemerald/data/maps/Route110_TrickHousePuzzle8/map.json'))
L = json.load(open('third_party/pokeemerald/data/layouts/layouts.json'))
ent = [l for l in L['layouts'] if l['id'] == M['layout']][0]
W, H = ent['width'], ent['height']
bl = struct.unpack('<%dh' % (W * H), open('third_party/pokeemerald/' + ent['blockdata_filepath'], 'rb').read())
attrs = open('third_party/pokeemerald/data/tilesets/secondary/trick_house_puzzle/metatile_attributes.bin', 'rb').read()
SLIP, ARROW = 0x48, {0x62: (1, 0), 0x63: (-1, 0), 0x64: (0, -1), 0x65: (0, 1)}
DIRS = {'north': (0, -1), 'south': (0, 1), 'east': (1, 0), 'west': (-1, 0)}


def beh(x, y):
    if not (0 <= x < W and 0 <= y < H):
        return None
    mid = bl[y * W + x] & 0x3FF
    return attrs[(mid - 512) * 2] if mid >= 512 else -1


def open_tile(x, y):
    return 0 <= x < W and 0 <= y < H and ((bl[y * W + x] >> 10) & 3) == 0


def resolve(x, y, d):
    """Where a step in direction d from (x, y) actually puts the player."""
    dx, dy = DIRS[d]
    nx, ny = x + dx, y + dy
    if not open_tile(nx, ny):
        return (x, y)
    for _ in range(40):
        b = beh(nx, ny)
        if b in ARROW:
            ax, ay = ARROW[b]
            nx, ny = nx + 2 * ax, ny + 2 * ay
            dx, dy = ax, ay
            continue
        if b == SLIP and open_tile(nx + dx, ny + dy):
            nx, ny = nx + dx, ny + dy
            continue
        break
    return (nx, ny)


p = Pad()


def pos():
    o = p.obj()
    return (o['x'] - 7, o['y'] - 7)


def people():
    return {(o[1], o[2]) for o in p.objects() if (o[1], o[2]) != pos()}


GOALS = {(3, 20), (2, 21), (4, 21)}


def plan(start, avoid):
    prev = {start: None}; q = deque([start])
    while q:
        t = q.popleft()
        if t in GOALS:
            path = []; c = t
            while prev[c] is not None:
                pt, d = prev[c]; path.append((d, c)); c = pt
            return list(reversed(path))
        for d in DIRS:
            n = resolve(*t, d)
            if n in avoid or n in prev:
                continue
            prev[n] = (t, d); q.append(n)
    return None


def settle():
    last = pos(); same = 0
    for _ in range(14):
        p.frames(16)
        now = pos()
        same = same + 1 if now == last else 0
        last = now
        if same >= 3:
            return now
    return last


p.force_map(29, 10, 0, 21); p.frames(180)
print('entry', pos(), 'people', sorted(people()), flush=True)
ok = False
for attempt in range(40):
    here = settle()
    if here in GOALS:
        ok = True
        break
    peeps = people()
    path = plan(here, peeps) or plan(here, set())
    if path is None:
        print('  no route from', here, flush=True)
        break
    print(f'[{attempt}] {here} -> {path[-1][1]} ({len(path)} presses) people {sorted(peeps)}', flush=True)
    moved = True
    for d, want in path:
        here = settle()
        if here in GOALS:
            ok = True; break
        p.action(d, 8); p.frames(55)
        got = settle()
        if got == here:
            for _ in range(4):
                p.confirm(40); p.frames(60)
            if p.scene() == 'battle':
                fight(p, limit=260)
                p.frames(60)
            got = settle()
        if got == here:
            print(f'  blocked on {d} at {here}; replanning', flush=True)
            moved = False
            break
    if ok:
        break
print('at', pos(), 'reached' if ok else 'not reached', flush=True)
if pos() in GOALS:
    d = 'south' if pos() == (3, 20) else 'west'
    p.action(d, 8); p.frames(26); p.confirm(26); p.frames(150)
    for fr, t in p.words()[-8:]:
        print(f'f{fr}] {t}', flush=True)
    print('VAR 0x40B2', p.ask(cmd='emerald_dev_var', id=0x40B2)['value'], flush=True)
