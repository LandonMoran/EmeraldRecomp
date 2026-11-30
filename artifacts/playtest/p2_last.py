import json,struct,sys
from collections import deque
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
from trick_house import fight
w,h=15,22
bl=struct.unpack('<%dh'%(w*h), open('third_party/pokeemerald/data/layouts/Route110_TrickHousePuzzle2/map.bin','rb').read())
stat={(i%w,i//w):(0 if (bl[i]>>10)&3==0 else 1) for i in range(w*h)}
WARPS={(0,21),(1,21),(13,1)}
BTN={(11,12):(1,13),(0,4):(5,6),(14,5):(7,15),(7,11):(14,12)}
GOALS={(14,13),(13,14),(15,14),(14,15)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def plan(cur, doors, goal_set):
    start=(cur, frozenset()); seen={start}; prev={}; q=deque([start]); goal=None
    while q:
        (x,y),o=q.popleft()
        if (x,y) in goal_set: goal=((x,y),o); break
        for dx,dy,dd in ((0,-1,'north'),(0,1,'south'),(1,0,'east'),(-1,0,'west')):
            t=(x+dx,y+dy)
            if not(0<=t[0]<w and 0<=t[1]<h) or t in WARPS: continue
            if stat[t]!=0 and t not in doors: continue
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
def walk(path):
    for d,tgt in path:
        tgt=tuple(tgt)
        for attempt in range(5):
            if pos()==tgt: break
            if p.scene()=="battle": fight(p,limit=250); continue
            p.action(d,8); p.frames(62)
            if pos()!=tgt:
                p.confirm(45); p.frames(45)
        if pos()!=tgt:
            print("stopped at",pos(),"want",tgt,flush=True); return False
    return True
print("start",pos(),flush=True)
path=plan(pos(), frozenset(), {(7,11)})
print("to button", None if path is None else len(path), flush=True)
if path and walk(path):
    print("on button",pos(),"temps",[p.ask(cmd='emerald_dev_var',id=0x4000+k)['value'] for k in range(4)],flush=True)
    path2=plan(pos(), frozenset({(14,12)}), GOALS)
    print("to scroll", None if path2 is None else len(path2), flush=True)
    if path2 and walk(path2):
        print("final",pos(),flush=True)
        if pos() in GOALS:
            x,y=pos()
            p.action("south" if (x,y)==(14,13) else ("north" if (x,y)==(14,15) else "east"),8); p.frames(26)
            p.confirm(26); p.frames(140)
            for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
            print("VAR 0x40AC", p.ask(cmd="emerald_dev_var",id=0x40AC)["value"],flush=True)
