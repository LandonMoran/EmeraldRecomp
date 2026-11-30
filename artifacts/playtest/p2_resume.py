import json, sys
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
route=json.load(open('artifacts/playtest/p2_route.json'))
BTN={(11,12),(0,4),(14,5),(7,11)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def go(d, settle=46):
    p.action(d,8); p.frames(settle)
    return pos()
cur=pos(); print("resume at",cur,flush=True)
i=155
while i < len(route):
    d,tgt=route[i]; tgt=tuple(tgt)
    if pos()==tgt: i+=1; continue
    done=False
    for attempt in (1,2,3):
        a=go(d, 80 if tgt in BTN else 50)
        if a==tgt: done=True; break
        print(f"  retry step {i} {d} want {tgt} got {a} (attempt {attempt})",flush=True)
    if not done:
        print("STOPPED at step",i,"want",tgt,"at",pos(),flush=True); break
    i+=1
    if i%30==0: print("step",i,"at",pos(),flush=True)
print("ended at",pos(),"route steps",len(route),flush=True)
if pos()==(14,13):
    p.action("south",8); p.frames(20); p.confirm(24); p.frames(90)
    for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
    print("VAR 0x40AC", p.ask(cmd="emerald_dev_var", id=0x40AC)["value"],flush=True)
