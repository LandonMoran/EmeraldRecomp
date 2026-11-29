import sys
sys.path.insert(0,'artifacts/playtest')
import p3_model as M
from pad import Pad
from trick_house import fight
p=Pad()
def pos():
    o=p.obj(); return (o["x"]-7,o["y"]-7)
def state():
    return p.ask(cmd="emerald_dev_var", id=0x4009)["value"]
def obstacles():
    me=pos(); return {(x,y) for _,x,y in p.objects(limit=24) if (x,y)!=me}
def walk(path):
    for i,(dd,tgt,st,us) in enumerate(path):
        tgt=tuple(tgt)
        for _ in range(5):
            if pos()==tgt: break
            if p.scene()=="battle": fight(p,limit=250); continue
            p.action(dd,8); p.frames(62)
            if pos()!=tgt:
                for _ in range(3):
                    p.confirm(45); p.frames(50)
        if pos()!=tgt:
            print("  stopped at",pos(),"want",tgt,flush=True); return False
        if tgt in M.PLATES:
            p.frames(60)
            print(f"  plate {tgt} -> VAR_TEMP_9 = {state()}",flush=True)
        if i%10==9: print("  step",i+1,"at",pos(),flush=True)
    return True
p.force_map(29,5,0,21); p.frames(170)
print("entry",pos(),"TEMP_9",state(),"TEMP_8",p.ask(cmd="emerald_dev_var",id=0x4008)["value"],flush=True)
path=M.plan(pos(), state(), blocked={(x,y) for g,x,y in p.objects(limit=24) if g!=86})
print("plan",None if path is None else len(path),flush=True)
if path and walk(path):
    print("final",pos(),"TEMP_9",state(),flush=True)
    if pos() in M.GOALS:
        p.action("west",8); p.frames(26); p.confirm(26); p.frames(140)
        for fr,t in p.words(): print(f"f{fr}] {t}",flush=True)
        print("VAR 0x40AD", p.ask(cmd="emerald_dev_var",id=0x40AD)["value"],flush=True)
