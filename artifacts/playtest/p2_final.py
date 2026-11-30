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
def clear(depth=0):
    """Press until the field is really accepting input again."""
    for _ in range(8):
        msg=(p.status().get("message") or "")
        if p.scene()=="overworld" and not msg:
            break
        if p.scene()=="battle":
            fight(p, limit=250); continue
        p.confirm(45); p.frames(40)
    for _ in range(30):
        sc=p.scene()
        if sc=="battle":
            n=fight(p,limit=250); print("battle presses",n,flush=True); continue
        if sc=="overworld" and not p.status().get("menu"):
            msg=(p.status().get("message") or "")
            if msg and ("battle" in msg.lower() or "seen you" in msg.lower()
                        or "GYM" in msg or "!" in msg):
                p.confirm(45); p.frames(50); continue
            break
        if sc in ("party","bag","menu","summary","pokedex","list"):
            p.cancel(30); p.frames(40); continue
        p.confirm(45); p.frames(40)
def go(d, settle=52):
    p.action(d,8); p.frames(settle); return pos()
def opened():
    temps=[p.ask(cmd="emerald_dev_var", id=0x4000+k)["value"] for k in range(4)]
    return frozenset(BTN[b] for i,b in enumerate([(11,12),(0,4),(14,5),(7,11)]) if temps[i])
def plan(frm, bad=frozenset()):
    op=opened(); start=(frm,op); seen={start}; prev={}; q=deque([start]); goal=None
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
    if not goal: return None
    path=[]; c=goal
    while c in prev:
        pm,dd=prev[c]; path.append((dd,c[0])); c=pm
    return list(reversed(path))

bad=set()
for attempt in range(5):
    cur=pos()
    if cur in GOALS: break
    path=plan(cur,bad)
    if not path: print("no plan from",cur,"open",sorted(opened()),flush=True); break
    print(f"attempt {attempt}: {len(path)} steps from {cur}",flush=True)
    stuck=False
    for d,tgt in path:
        cur=pos()
        if cur==tgt: continue
        clear()
        ok=False
        for _ in range(3):
            a=go(d, 90 if tgt in BTN else 54)
            if a==tgt: ok=True; break
        if not ok:
            p.start(30); p.frames(30); p.cancel(30); p.frames(40)   # release a stale script lock
            a=go(d, 90 if tgt in BTN else 54)
            if a==tgt: ok=True
        if not ok:
            print("refused",d,tgt,"from",cur,"now",pos(),flush=True)
            clear()
            if pos()!=cur: continue
            bad.add(tgt); stuck=True; break
    if not stuck: break
print("final pos",pos(),"open",sorted(opened()),"bad",sorted(bad),flush=True)
if pos() in GOALS:
    x,y=pos(); p.action("south" if (x,y)==(14,13) else "north",8); p.frames(24)
    p.confirm(26); p.frames(110)
    for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
    print("VAR 0x40AC", p.ask(cmd="emerald_dev_var", id=0x40AC)["value"],flush=True)
