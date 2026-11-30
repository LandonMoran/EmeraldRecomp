"""Show the new Trick House gate and arrow cues in the running game."""
import sys
sys.path.insert(0, 'artifacts/playtest')
from pad import Pad

p = Pad()


def pos():
    o = p.obj()
    return (o['x'] - 7, o['y'] - 7)


def speak_since(mark, label):
    lines = [(fr, t) for fr, t in p.words() if fr >= mark]
    print(f'--- {label}')
    if not lines:
        print('    (nothing spoken)')
    for fr, t in lines:
        print(f'    f{fr}] {t}')


print('=== ROOM 6: rotating gates')
for spot, gate, d in (((13, 5), (14, 5), 'east'), ((14, 6), (14, 5), 'north'),
                      ((9, 14), (10, 14), 'east'), ((3, 9), (3, 10), 'south')):
    p.force_map(29, 8, *spot); p.frames(200)
    if pos() != spot:
        print(f'  placement at {spot} landed at {pos()}, skipping')
        continue
    st = p.status()['status']
    print(f'  at {spot}: {st}')
    mark = p.status().get('frame', 0) - 400
    p.action(d, 6); p.frames(150)
    print(f'  pressed {d} -> now at {pos()}')
    speak_since(mark, f'after walking {d} into the gate at {gate}')
    break

print()
print('=== ROOM 7: arrow tiles and colour buttons')
p.force_map(29, 9, 11, 2); p.frames(200)
print('  placed', pos())
mark = p.status().get('frame', 0) - 400
p.action('west', 6); p.frames(150)
print('  faced west -> at', pos(), '|', p.status()['status'])
speak_since(mark, 'facing the arrow tile at 10,2')

mark = p.status().get('frame', 0)
p.force_map(29, 9, 8, 18); p.frames(200)
print('  placed', pos(), '|', p.status()['status'])
mark = p.status().get('frame', 0) - 400
p.action('south', 6); p.frames(220)
print('  stepped south ->', pos())
speak_since(mark, 'stepping onto the yellow button at 8,19')
