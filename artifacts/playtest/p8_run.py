import json,struct,sys
from collections import deque
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
from trick_house import fight
L=json.load(open('third_party/pokeemerald/data/layouts/layouts.json'))
ent=[l for l in L['layouts'] if l['id']=='LAYOUT_ROUTE110_TRICK_HOUSE_PUZZLE8'][0]
W,H=ent['width'],ent['height']
bl=struct.unpack('<%dh'%(W*H), open('third_party/pokeemerald/'+ent['blockdata_filepath'],'rb').read())
attrs=open('third_party/pokeemerald/data/tilesets/secondary/trick_house_puzzle/metatile_attributes.bin','rb').read()
def beh(x,y):
    mid=bl[y*W+x]&0x3FF
    return attrs[(mid-512)*2] if mid>=512 else -1
def passable(x,y):
    if not(0<=x<W and 0<=y<H): return False
    return ((bl[y*W+x]>>10)&3)==0
def slide(x,y): return passable(x,y) and beh(x,y)==72
DIRS={'north':(0,-1),'south':(0,1),'east':(1,0),'west':(-1,0)}
WARPS={(1,21),(13,1),(0,21)}
def move(t,d):
    dx,dy=DIRS[d]; x,y=t[0]+dx,t[1]+dy
    if not passable(x,y): return t
    while slide(x+dx,y+dy): x,y=x+dx,y+dy
    return (x,y)
GOALS={(4,21),(2,21),(3,20)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
p.force_map(29,10,0,21); p.frames(180)
start=pos(); print("entry",start,flush=True)
prev={start:None}; q=deque([start]); goal=None
while q:
    t=q.popleft()
    if t in GOALS: goal=t; break
    for d in DIRS:
        n=move(t,d)
        if n in prev or (n in WARPS and n!=start): continue
        prev[n]=(t,d); q.append(n)
print("goal",goal,flush=True)
if goal:
    path=[]; c=goal
    while prev[c]:
        pt,d=prev[c]; path.append((d,c)); c=pt
    path.reverse()
    print("route",len(path),"presses",flush=True)
    for d,tgt in path:
        for _ in range(4):
            if pos()==tgt: break
            if p.scene()=="battle": fight(p,limit=250)
            p.action(d,8); p.frames(110)
            if pos()!=tgt:
                for _ in range(2):
                    p.confirm(45); p.frames(50)
        print(f"  {d} -> {pos()} (want {tgt})",flush=True)
        if pos()!=tgt:
            print("  mismatch, stopping",flush=True); break
    print("final",pos(),flush=True)
    if pos()==(4,21):
        p.action("west",8); p.frames(26); p.confirm(26); p.frames(140)
        for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
        print("VAR 0x40B2", p.ask(cmd="emerald_dev_var",id=0x40B2)["value"],flush=True)
