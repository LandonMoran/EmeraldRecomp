import struct, sys
from collections import deque
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
from trick_house import fight
W,H=15,22
BL=struct.unpack('<%dh'%(W*H), open('third_party/pokeemerald/data/layouts/Route110_TrickHousePuzzle2/map.bin','rb').read())
STAT={(i%W,i//W):(0 if (BL[i]>>10)&3==0 else 1) for i in range(W*H)}
WARPS={(0,21),(1,21),(13,1)}
BTN={(11,12):(1,13),(0,4):(5,6),(14,5):(7,15),(7,11):(14,12)}
BUTTONS=[(11,12),(0,4),(14,5),(7,11)]
GOALS={(14,13),(13,14),(15,14),(14,15)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def temps():
    return [p.ask(cmd="emerald_dev_var", id=0x4001+k)["value"] for k in range(4)]
def doors():
    t=temps(); return frozenset(BTN[b] for i,b in enumerate(BUTTONS) if t[i])
def obstacles():
    me=pos(); return {(x,y) for _,x,y in p.objects(limit=24) if (x,y)!=me}
def plan(goal_set):
    op0=doors(); blocked=obstacles()
    s=(pos(),op0); seen={s}; prev={}; q=deque([s]); goal=None
    while q:
        (x,y),op=q.popleft()
        if (x,y) in goal_set: goal=((x,y),op); break
        for dx,dy,dd in ((0,-1,'north'),(0,1,'south'),(1,0,'east'),(-1,0,'west')):
            t=(x+dx,y+dy)
            if not(0<=t[0]<W and 0<=t[1]<H) or t in WARPS or t in blocked: continue
            if STAT[t]!=0 and t not in op: continue
            no=set(op)
            if t in BTN: no.add(BTN[t])
            st=(t,frozenset(no))
            if st in seen: continue
            seen.add(st); prev[st]=(((x,y),op),dd); q.append(st)
    if goal is None: return None
    path=[]; c=goal
    while c in prev:
        pm,dd=prev[c]; path.append((dd,c[0])); c=pm
    return list(reversed(path))
def step(d,tgt):
    for _ in range(4):
        if pos()==tgt: return True
        if p.scene()=="battle": fight(p,limit=250)
        p.action(d,8); p.frames(62)
        if pos()==tgt: return True
        p.confirm(45); p.frames(45)
    return pos()==tgt
print("at",pos(),"temps",temps(),"doors",sorted(doors()),flush=True)
path=plan({(7,11)})
print("to button4:", None if path is None else len(path),flush=True)
if path:
    for d,tgt in path:
        if not step(d,tuple(tgt)):
            print("stopped",pos(),"want",tgt,flush=True); path=None; break
print("at",pos(),"temps",temps(),flush=True)
if pos()==(7,11):
    path=plan(GOALS)
    print("to scroll:", None if path is None else len(path),flush=True)
    if path:
        for d,tgt in path:
            if not step(d,tuple(tgt)):
                print("stopped",pos(),"want",tgt,flush=True); break
        print("final",pos(),flush=True)
        if pos() in GOALS:
            x,y=pos()
            face={(14,13):'south',(14,15):'north',(13,14):'east',(15,14):'west'}[x,y]
            p.action(face,8); p.frames(26); p.confirm(26); p.frames(140)
            for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
            print("VAR 0x40AC", p.ask(cmd="emerald_dev_var",id=0x40AC)["value"],flush=True)
