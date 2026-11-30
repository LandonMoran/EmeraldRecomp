import json, struct, sys
from collections import deque
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
from trick_house import fight

L=json.load(open('third_party/pokeemerald/data/layouts/layouts.json'))
ent=[l for l in L['layouts'] if l['id']=='LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE2'][0]
w,h=ent['width'],ent['height']
bl=struct.unpack('<%dh'%(w*h), open('third_party/pokeemerald/'+ent['blockdata_filepath'],'rb').read())
stat={(i%w,i//w):(0 if (bl[i]>>10)&3==0 else 1) for i in range(w*h)}
WARPS={(0,21),(1,21),(13,1)}
BTN={(11,12):(1,13),(0,4):(5,6),(14,5):(7,15),(7,11):(14,12)}
GOALS={(14,13),(13,14),(15,14),(14,15)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def go(d, settle=52):
    p.action(d,8); p.frames(settle); return pos()
def opened():
    temps=[p.ask(cmd="emerald_dev_var", id=0x4000+k)["value"] for k in range(4)]
    return frozenset(BTN[b] for i,b in enumerate([(11,12),(0,4),(14,5),(7,11)]) if temps[i])

print("scene", p.scene(), "at", pos(), flush=True)
n=fight(p); print("battle presses", n, "scene now", p.scene(), flush=True)
if p.scene()!="overworld" and p.scene()!="field":
    for _ in range(6): p.confirm(40)
print("after fight at", pos(), "scene", p.scene(), flush=True)

bad=set()
for attempt in range(4):
    cur=pos()
    if cur in GOALS: break
    op=opened()
    start=(cur, op); seen={start}; prev={}; q=deque([start]); goal=None
    while q:
        (x,y),o=q.popleft()
        if (x,y) in GOALS: goal=((x,y),o); break
        for dx,dy,dd in ((0,-1,'north'),(0,1,'south'),(1,0,'east'),(-1,0,'west')):
            t=(x+dx,y+dy)
            if not(0<=t[0]<w and 0<=t[1]<h) or t in WARPS or t in bad: continue
            if stat[t]!=0 and t not in o: continue
            no=set(o)
            if t in BTN: no.add(BTN[t])
            st=(t,frozenset(no))
            if st in seen: continue
            seen.add(st); prev[st]=(((x,y),o),dd); q.append(st)
    if not goal: print("no route from",cur,"open",sorted(op),flush=True); break
    path=[]; c=goal
    while c in prev:
        pm,dd=prev[c]; path.append((dd,c[0])); c=pm
    path.reverse()
    print(f"plan {attempt}: {len(path)} steps from {cur}, buttons {[t for dd,t in path if t in BTN]}", flush=True)
    for d,tgt in path:
        if pos()==tgt: continue
        ok=False
        for _ in range(3):
            a=go(d, 85 if tgt in BTN else 52)
            if a==tgt: ok=True; break
        if not ok:
            print("refused",d,tgt,"at",pos(),"-> marking tile bad",flush=True)
            bad.add(tgt); break
print("final", pos(), "scene", p.scene(), flush=True)
print("VAR_TEMP", [p.ask(cmd="emerald_dev_var", id=0x4000+k)["value"] for k in range(4)], flush=True)
