"""Find the Old Rod (a Key Item) in the bag, use it, and cast into the sea on Route 104."""
import re
import sys

sys.path.insert(0, "artifacts/playtest")
from pad import Pad

REPORT = "artifacts/playtest/reports/fishing.txt"


def tail(p, tag, n=4):
    p.flush_speech(tag)
    lines = [
        l.strip()
        for l in open(REPORT).read().splitlines()
        if l.strip() and not l.startswith("#")
    ]
    return [l.split("] ", 1)[1] if "] " in l else l for l in lines[-n:]]


p = Pad(transcript=REPORT)

# Already standing in the bag from the previous probe; get back to the field first.
for _ in range(5):
    p.action("cancel", 18); p.frames(24)
print("field:", tail(p, "field", 2), flush=True)

p.ask(cmd="emerald_dev_give", item=262, qty=1)          # ITEM_OLD_ROD
p.action("start", 30); p.frames(45)
for _ in range(7):
    if any(l.upper().startswith("BAG") for l in tail(p, "pos", 2)):
        break
    p.action("down", 12); p.frames(18)
p.confirm(50); p.frames(55)
print("bag:", tail(p, "bag", 4), flush=True)

for i in range(6):
    lines = tail(p, f"pocket{i}", 4)
    print("pocket", i, lines, flush=True)
    if any("KEY" in l.upper() for l in lines):
        break
    p.action("right", 14); p.frames(26)

found = False
for i in range(40):
    lines = tail(p, f"item{i}", 3)
    if any("ROD" in l.upper() for l in lines):
        found = True
        print("FOUND", lines, flush=True)
        break
    p.action("down", 10); p.frames(16)
print("found:", found, "tail:", tail(p, "last", 2), flush=True)
if found:
    p.confirm(50); p.frames(45); print("after A:", tail(p, "use", 4), flush=True)
    p.confirm(60); p.frames(60); print("after use:", tail(p, "used", 4), flush=True)
    for _ in range(5):
        p.action("cancel", 20); p.frames(30)
    print("closed:", tail(p, "closed", 3), flush=True)
    p.action("down", 12); p.frames(25)                  # face the sea
    p.confirm(45); p.frames(90); print("cast:", tail(p, "cast", 4), flush=True)
    p.confirm(45); p.frames(90); print("bite:", tail(p, "bite", 4), flush=True)
