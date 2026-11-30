import json,struct,sys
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
def obstacle_set(extra=frozenset()):
    s={(x,y) for g,x,y in p.objects(limit=24) if (x,y)!=pos()}
    return s|set(extra)
def opened():
    t=[p.ask(cmd="emerald_dev_var",id=0x4000+k)["value"] for k in range(4)]
    return frozenset(BTN[b] for i,b in enumerate([(11,12),(0,4),(14,5),(7,11)]) if t[i])
def plan(cur,bad):
    op=opened(); blocked=obstacle_set(bad)
    start=(cur,op); seen={start}; prev={}; q=deque([start]); goal=None
    while q:
        (x,y),o=q.popleft()
        if (x,y) in GOALS: goal=((x,y),o); break
        for dx,dy,dd in ((0,-1,'north'),(0,1,'south'),(1,0,'east'),(-1,0,'west')):
            t=(x+dx,y+dy)
            if not(0<=t[0]<w and 0<=t[1]<h) or t in WARPS or t in blocked: continue
            if stat[t]!=0 and t not in o: continue
            no=set(o)
            if t in BTN: no.add(BTN[t])
            st=(t,frozenset(no))
            if st in seen: continue
            seen.add(st); prev[st]=(((x,y),o),dd); q.append(st)
    if not goal: return None
    path=[]; c=goal
    while c in prev:
        pm,dd=prev[c]; path.append((dd,c[0])); c=pm
    return list(reversed(path))
bad=set()
for attempt in range(6):
    cur=pos()
    if cur in GOALS: break
    path=plan(cur,bad)
    if path is None: print("no plan from",cur,"bad",sorted(bad),flush=True); break
    print(f"attempt {attempt}: {len(path)} steps from {cur}",flush=True)
    stuck=False
    for i,(d,tgt) in enumerate(path):
        tgt=tuple(tgt)
        if pos()==tgt: continue
        if p.scene()=="battle": fight(p,limit=200)
        ok=False
        for _ in range(2):
            p.action(d,8); p.frames(58)
            if pos()==tgt: ok=True; break
        if not ok:
            p.start(28); p.frames(28); p.cancel(28); p.frames(36)
            p.action(d,8); p.frames(58)
            ok = pos()==tgt
        if not ok:
            print("refused",d,tgt,"at",pos(),flush=True); bad.add(tgt); stuck=True; break
    if not stuck: break
print("final",pos(),"bad",sorted(bad),"temps",[p.ask(cmd='emerald_dev_var',id=0x4000+k)['value'] for k in range(4)],flush=True)
if pos() in GOALS:
    x,y=pos()
    p.action("south" if (x,y)==(14,13) else ("north" if (x,y)==(14,15) else "east"),8); p.frames(26)
    p.confirm(26); p.frames(140)
    for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
    print("VAR 0x40AC", p.ask(cmd="emerald_dev_var",id=0x40AC)["value"],flush=True)
