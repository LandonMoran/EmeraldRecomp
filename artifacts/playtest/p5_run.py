"""Trick House puzzle 5 (Mechadoll quiz chain), pad only.

Each Mechadoll stands in a corridor and is armed by a line of coord triggers in
front of it. The quiz is a msgbox with the question followed by a multichoice
menu; scripts.inc pins the correct menu index per question
(`case N, ..._CorrectAnswer`) and a wrong answer ends the challenge, so the
question is identified from the text the mod reads out and the menu cursor is
driven to the pinned index using the mod's own reported selection.
"""
import json, re, struct, sys
from collections import deque
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad
from trick_house import fight

MAP = (29, 7)
M = json.load(open('third_party/pokeemerald/data/maps/Route110_TrickHousePuzzle5/map.json'))
L = json.load(open('third_party/pokeemerald/data/layouts/layouts.json'))
ent = [l for l in L['layouts'] if l['id'] == M['layout']][0]
W, H = ent['width'], ent['height']
bl = struct.unpack('<%dh' % (W * H), open('third_party/pokeemerald/' + ent['blockdata_filepath'], 'rb').read())


def open_tile(x, y):
    if not (0 <= x < W and 0 <= y < H):
        return False
    return ((bl[y * W + x] >> 10) & 3) == 0


TRIG = {}
for o in M['coord_events']:
    n = int(o['script'].split('Mechadoll')[1][0])
    TRIG.setdefault(n, set()).add((o['x'], o['y']))

QUIZ = {
    (1, 1): (['not found', 'ROUTE 110'], 2), (1, 2): (['WATER type'], 0), (1, 3): (['does not use'], 0),
    (2, 1): (['did WALLY'], 1), (2, 2): (['was chasing'], 2), (2, 3): (['did TEAM AQUA'], 0),
    (3, 1): (['costs more'], 0), (3, 2): (['GREAT BALL'], 2), (3, 3): (['SODA POP'], 1),
    (4, 1): (['SEASHORE'], 0), (4, 2): (['LAVARIDGE'], 0), (4, 3): ["TRAINER'S SCHOOL", 1][0:0] or (["TRAINER'S SCHOOL"], 1),
    (5, 1): (['FAN CLUB'], 1), (5, 2): (['FORTREE'], 0), (5, 3): (['CYCLING ROAD'], 2),
}
p = Pad()


def pos():
    o = p.obj()
    return (o['x'] - 7, o['y'] - 7)


def objects():
    return {(o[1], o[2]) for o in p.objects()}


def clear_boxes():
    """A walk press sent to an open text box is swallowed and looks like a wall.
    `message` in the status is sticky (it keeps the last spoken line), so this
    presses A a fixed number of times instead of watching for it to empty."""
    for _ in range(4):
        p.confirm(40); p.frames(60)


def walk_to(targets, max_steps=60):
    clear_boxes()
    for _ in range(max_steps):
        cur = pos()
        if cur in targets:
            return True
        blocked = objects()
        q = deque([cur]); prev = {cur: None}; hit = None
        while q:
            t = q.popleft()
            if t in targets and t != cur:
                hit = t; break
            for d, (dx, dy) in (('north', (0, -1)), ('south', (0, 1)), ('east', (1, 0)), ('west', (-1, 0))):
                n = (t[0] + dx, t[1] + dy)
                if n in prev or not open_tile(*n) or n in blocked:
                    continue
                prev[n] = (t, d); q.append(n)
        if hit is None:
            print('  no path from', cur, 'to', sorted(targets)[:3], flush=True)
            return False
        path = []; c = hit
        while prev[c] is not None:
            pt, d = prev[c]; path.append(d); c = pt
        path.reverse()
        print('  walking', cur, '->', hit, f'({len(path)} steps)', flush=True)
        for i, d in enumerate(path):
            if pos() in targets:
                return True
            if p.scene() == 'battle':
                fight(p, limit=250)
            before = pos()
            p.action(d, 6); p.frames(50)
            if pos() == before:
                for _ in range(4):
                    p.confirm(40); p.frames(60)
                p.action(d, 6); p.frames(50)
            if pos() == before:
                print(f'  stuck on {d} at {before}', flush=True)
                return False
    return pos() in targets


def since(mark):
    return ' '.join(t for fr, t in p.words() if fr >= mark).upper()


def answer(doll):
    """Press A one at a time. The moment the multichoice is up, identify the
    question from everything spoken since the trigger and pick the pinned index.
    Never press A while the menu is open unless the question is known."""
    mark = p.status().get('frame', 0)
    for _ in range(20):
        if p.status().get('menu'):
            shown = since(mark)
            found = None
            for (d, n), (phrases, idx) in QUIZ.items():
                if d == doll and all(x.upper() in shown for x in phrases):
                    found = (n, idx)
            if not found:
                print('  menu up but question unknown:', shown[-160:], flush=True)
                return False
            print(f'  doll {doll} quiz {found[0]} -> option {found[1] + 1}', flush=True)
            for _ in range(8):
                if p.status().get('selected') == found[1]:
                    break
                p.action('south', 6); p.frames(60)
            p.confirm(50); p.frames(220)
            for _ in range(5):
                p.confirm(45); p.frames(80)
            tail = since(mark)[-200:]
            print('  result:', tail[-120:], flush=True)
            return 'CONGRATULATIONS' in tail
        p.confirm(45); p.frames(85)
    print('  menu never appeared; last words:', since(mark)[-140:], flush=True)
    return False


for attempt in range(3):
    p.force_map(*MAP, 0, 21); p.frames(180)
    print(f'=== attempt {attempt} entry', pos(), flush=True)
    done = set()
    failed = False
    for step in range(14):
        if len(done) == 5:
            break
        line = set()
        for n in range(1, 6):
            if n not in done:
                line |= TRIG[n]
        print(f'[{step}] done {sorted(done)} -> {sorted(line)[:4]}', flush=True)
        if not walk_to(line):
            failed = True; break
        cur = pos()
        doll = next((n for n in range(1, 6) if cur in TRIG[n] and n not in done), None)
        print('  landed', cur, 'doll', doll, flush=True)
        if doll is None:
            continue
        p.frames(90)
        if not answer(doll):
            failed = True; break
        done.add(doll)
    if failed or len(done) < 5:
        continue
    ok = walk_to({(10, 21), (12, 21)})
    print('  at scroll', pos(), ok, flush=True)
    if ok:
        d = 'east' if pos() == (10, 21) else 'west'
        p.action(d, 8); p.frames(26); p.confirm(26); p.frames(160)
        mark = p.status().get('frame', 0)
        for fr, t in p.words():
            if fr >= mark: print(f'f{fr}] {t}', flush=True)
        print('VAR 0x40AF', p.ask(cmd='emerald_dev_var', id=0x40AF)['value'], flush=True)
        break
print('final', pos(), flush=True)
