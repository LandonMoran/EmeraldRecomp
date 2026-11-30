import json, sys
sys.path.insert(0,'artifacts/playtest')
from pad import Pad
route=json.load(open('artifacts/playtest/p2_route2.json'))
BTN={(11,12),(0,4),(14,5),(7,11)}
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def go(d, settle=50):
    p.action(d,8); p.frames(settle)
    return pos()
print("resume at",pos(),flush=True)
i=0
while i<len(route):
    d,tgt=route[i]; tgt=tuple(tgt)
    if pos()==tgt: i+=1; continue
    ok=False
    for _ in range(3):
        a=go(d, 85 if tgt in BTN else 52)
        if a==tgt: ok=True; break
        print(f"  retry {i} {d} want {tgt} got {a}",flush=True)
    if not ok:
        print("STOPPED",i,d,tgt,"at",pos(),flush=True); break
    i+=1
    if i%25==0: print("step",i,"at",pos(),flush=True)
print("ended at",pos(),"of",len(route),flush=True)
print("VAR_TEMP", [p.ask(cmd="emerald_dev_var", id=0x4000+k)["value"] for k in range(4)],flush=True)
if pos()==(14,13):
    p.action("south",8); p.frames(24); p.confirm(24); p.frames(95)
    for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
    print("VAR 0x40AC", p.ask(cmd="emerald_dev_var", id=0x40AC)["value"],flush=True)
