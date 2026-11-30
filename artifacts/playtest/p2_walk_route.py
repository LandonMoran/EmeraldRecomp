import json, sys
sys.path.insert(0,'artifacts/playtest')
from pad import Pad

route=json.load(open('artifacts/playtest/p2_route.json'))
BTN={(11,12),(0,4),(14,5),(7,11)}
p=Pad()

def pos():
    o=p.obj(); return (o["x"]-7, o["y"]-7)

def go(d, settle=46):
    p.action(d,8); p.frames(settle)
    return pos()

press={"north":"north","south":"south","east":"east","west":"west"}
print("mapping fixed from layout", flush=True)

p.force_map(29,4,0,21); p.frames(170)
print("start", pos(), "map", p.map_name(), flush=True)
bad=[]; cur=(0,21)
for i,(d,tgt) in enumerate(route):
    tgt=tuple(tgt)
    pad_dir=press[d]
    if pad_dir is None: bad.append((i,d,tgt,"no pad dir")); break
    a=go(pad_dir, 70 if tgt in BTN else 46)
    if a!=tgt:
        bad.append((i,d,tgt,a)); print("MISMATCH step",i,d,"->pad",pad_dir,"want",tgt,"got",a,flush=True); break
    cur=a
    if i%40==39: print("step",i+1,"at",a,flush=True)
print("walk done: steps",len(route),"mismatches",len(bad),"at",pos(),flush=True)
json.dump({"mismatches":bad,"final":list(pos()),"buttons":sorted(BTN)},open('artifacts/playtest/p2_walk_result.json','w'),indent=1)
