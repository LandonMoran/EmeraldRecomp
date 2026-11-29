"""Break one breakable rock on every map the repo lists, from the pad.

`docs/PUZZLE_PLAYTEST.md` says `OBJ_EVENT_GFX_BREAKABLE_ROCK` (graphics id 86)
appears in 14 maps. This drives them one at a time: warp next to a rock with
`force_map`, walk-free the field, face the rock, answer the prompt, and watch
the object board until that rock is gone, then walk onto the tile it held.

Each map's outcome is printed as one block and appended to the report, so a map
that refuses (no rock loaded, warp refused, rock not a temp object) is recorded
with the words the game said rather than skipped.

    python3 artifacts/playtest/rock_sweep.py --maps Route114 Route115
"""

import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from maps import Grid  # noqa: E402
from pad import Pad  # noqa: E402

ROOT = os.path.join(os.path.dirname(os.path.dirname(HERE)), "third_party", "pokeemerald")
ROCK_GFX = 86
REPORT = os.path.join(HERE, "reports", "rock-smash.txt")

# name, map group, map num, layout, rock tiles (from each map's own map.json)
MAPS = {
    "Route114": (0, 29, "LAYOUT_ROUTE114",
                 [(12, 43), (29, 53), (30, 54), (22, 69), (11, 64)]),
    "Route115": (0, 30, "LAYOUT_ROUTE115", [(29, 50)]),
    "Route111": (0, 26, "LAYOUT_ROUTE111", [(18, 101), (19, 100)]),
    "GraniteCave_B2F": (24, 9, "LAYOUT_GRANITE_CAVE_B2F",
                        [(5, 14), (3, 14), (2, 16), (7, 12), (4, 22), (6, 22), (3, 21)]),
    "RusturfTunnel": (24, 4, "LAYOUT_RUSTURF_TUNNEL", [(24, 5), (24, 4)]),
    "SeafloorCavern_Room1": (24, 28, "LAYOUT_SEAFLOOR_CAVERN_ROOM1", [(5, 10)]),
    "SeafloorCavern_Room2": (24, 29, "LAYOUT_SEAFLOOR_CAVERN_ROOM2", [(8, 7), (9, 3)]),
    "SeafloorCavern_Room5": (24, 32, "LAYOUT_SEAFLOOR_CAVERN_ROOM5", [(3, 13), (13, 8)]),
    "MirageTower_3F": (24, 96, "LAYOUT_MIRAGE_TOWER_3F", [(3, 7), (4, 8)]),
    "MirageTower_4F": (24, 97, "LAYOUT_MIRAGE_TOWER_4F", [(6, 7)]),
    "SafariZone_North": (26, 1, "LAYOUT_SAFARI_ZONE_NORTH",
                         [(25, 10), (25, 13), (28, 14), (23, 6), (20, 7), (27, 7)]),
    "SafariZone_Northeast": (26, 12, "LAYOUT_SAFARI_ZONE_NORTHEAST",
                             [(11, 11), (8, 13), (9, 7), (8, 10), (12, 8)]),
}

# Flags that hide a listed rock. Temp flags (FLAG_TEMP_*) are cleared by the game
# on every map load, so those maps need nothing; RusturfTunnel's two rocks are on
# permanent hide flags and only exist once the tunnel's story has cleared them.
REVEAL = {"RusturfTunnel": [931, 932]}   # FLAG_HIDE_RUSTURF_TUNNEL_ROCK_1/_2

# Tiles next to a rock, in the order they are tried: direction name, delta.
ADJACENT = [
    ("down", (0, 1)),    # player one tile below the rock, facing north
    ("up", (0, -1)),
    ("right", (-1, 0)),
    ("left", (1, 0)),
]
FACE = {"down": "up", "up": "down", "right": "left", "left": "right"}
# Facing byte the game stores: 1 south, 2 north, 3 west, 4 east (read off the pad
# in this session at Route 115 by pressing each direction).
FACING_OF = {"down": 1, "up": 2, "left": 3, "right": 4}


def flag_id(name):
    """The number the game uses for a named flag, from the decomp's flags.h."""
    src = open(os.path.join(ROOT, "include", "constants", "flags.h")).read()
    defs = {}
    for m in re.finditer(r"#define\s+(FLAG_\w+)\s+(.+)", src):
        defs[m.group(1)] = m.group(2).split("//")[0].strip()
    extra = {"SYSTEM_FLAGS": "0x860", "TRAINER_FLAGS_START": "0x500",
             "TRAINER_FLAGS_END": "0x85F", "TRAINER_REGISTERED_FLAGS_START": "0x15C"}
    def ev(name, depth=0):
        if name in extra and name not in defs:
            return int(extra[name], 0)
        if name not in defs or depth > 60:
            raise KeyError(name)
        e = defs[name]
        for n in set(re.findall(r"\b[A-Z_][A-Z0-9_]*\b", e)):
            if n in defs or n in extra:
                e = re.sub(r"\b%s\b" % n, str(ev(n, depth + 1)), e)
        return int(eval(e, {"__builtins__": {}}))
    return ev(name)


def new_text(p, seq):
    out = []
    for fr, text in p.words():
        out.append((fr, text))
    return out


def clear_battle(p, limit=45):
    """Finish a battle a map's trainer started, so the rock work can go on.

    Route maps have trainers whose sight line covers the rock, and the sight
    check runs the frame the map loads, before any pad press. The battle is
    fought out with the same FIGHT-first-move A presses a player uses; nothing
    about its result is forced.
    """
    presses = 0
    while p.scene() == "battle" and presses < limit:
        p.confirm(55)
        p.frames(160)
        presses += 1
    return presses


def settle(p, rounds=3):
    """Give a map a moment to send its trainers, and answer any that arrive.

    A trainer walks up over several frames after the map loads, so a single
    clear_battle() at warp time can miss it and the next A press lands in the
    battle intro instead of the rock prompt.
    """
    fought = 0
    for _ in range(rounds):
        p.frames(170)
        if p.scene() == "battle":
            fought += clear_battle(p)
            p.frames(170)
    return fought


def rock_on_board(p, tile):
    for gfx, x, y in p.objects():
        if gfx == ROCK_GFX and (x, y) == tile:
            return True
    return False


def try_rock(p, name, group, num, layout_grid, rock):
    """Warp beside one rock and break it. Returns a result dict or None."""
    rx, ry = rock
    failure = None
    for direction, (dx, dy) in ADJACENT:
        ax, ay = rx + dx, ry + dy
        # The layout's collision byte is not the whole story: a tile a ledge or a
        # door sits on still holds a player, and the game lets force_map put one
        # there (Route 115's only rock is stood on from such a tile). So the
        # adjacent tile is tried even when the grid calls it impassable; the
        # warp's own position check below is what decides.
        # Clear anything the previous map left open, then warp.
        p.cancel(60)
        p.frames(140)
        p.force_map(group, num, ax, ay)
        p.ask(cmd="emerald_dev_free")
        p.frames(200)
        fought = settle(p)
        if fought:
            p.frames(200)
        o = p.obj()
        if (o["x"] - 7, o["y"] - 7) != (ax, ay):
            continue
        if not rock_on_board(p, rock):
            failure = {"rock": rock, "stand": (ax, ay), "result": "no rock object on the board"}
            continue
        # Face it. Walking into a rock only turns the player, so one press is
        # the same turn a player makes before pressing A.
        for _ in range(3):
            p.action(FACE[direction], 50)
            p.frames(170)
            if p.obj()["facing"] == FACING_OF[FACE[direction]]:
                break
        prompt = []
        for _ in range(4):
            if p.scene() == "battle":
                settle(p)
                for _ in range(3):
                    p.action(FACE[direction], 50)
                    p.frames(170)
                    if p.obj()["facing"] == FACING_OF[FACE[direction]]:
                        break
                continue
            p.confirm(85)
            p.frames(340)
            prompt += list(p.words())
            if any("ROCK SMASH" in t for _, t in prompt):
                break
        if not any("ROCK SMASH" in t for _, t in prompt):
            failure = {"rock": rock, "stand": (ax, ay), "result": "no prompt",
                       "said": prompt[-2:] or []}
            continue
        p.confirm(85)
        p.frames(430)
        said = list(p.words())
        removed = False
        for _ in range(4):
            if not rock_on_board(p, rock):
                removed = True
                break
            p.confirm(75)
            p.frames(300)
        if not removed:
            failure = {"rock": rock, "stand": (ax, ay), "result": "rock still on the board",
                       "said": said[-2:]}
            continue
        # One more press releases the field after the smash message, then walk
        # into the tile the rock was holding, i.e. the way the player faced.
        p.confirm(75)
        p.frames(240)
        fought2 = clear_battle(p)
        moved = False
        o2 = p.obj()
        for _ in range(2):
            moved, o2 = p.step(FACE[direction], settle=140)
            if moved:
                break
            p.confirm(70)
            p.frames(200)
        return {"rock": rock, "stand": (ax, ay), "result": "broken",
                "prompt": prompt, "said": said,
                "battles": fought + fought2,
                "walked_onto": moved and (o2["x"] - 7, o2["y"] - 7) == rock}
    return failure


def run_map(p, name):
    group, num, layout, rocks = MAPS[name]
    grid = Grid(layout)
    lines = []
    for rock in rocks:
        try:
            res = try_rock(p, name, group, num, grid, rock)
        except SystemExit:
            raise
        except Exception as exc:  # a refused warp shows up here, not as a skip
            res = {"rock": rock, "result": "harness error: %s" % exc}
        if res is None:
            continue
        lines.append(res)
        if res["result"] == "broken":
            break
    if not lines:
        return {"map": name, "result": "no rock tile with a walkable neighbour"}
    best = lines[-1]
    best["map"] = name
    best["tried"] = lines
    return best


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--maps", nargs="*", default=None)
    args = ap.parse_args()
    names = args.maps or list(MAPS)
    p = Pad(transcript=REPORT)
    p.log_seq = max([x["seq"] for x in (p.ask(cmd="emerald_a11y_log").get("utterances") or [{"seq": 0}])])
    # The two gates the last run established: the badge and the HM in the bag.
    p.ask(cmd="emerald_dev_flag", id=2153, set=1)
    p.ask(cmd="emerald_dev_give", item=344, qty=1)
    results = []
    for name in names:
        for fid in REVEAL.get(name, []):
            p.ask(cmd="emerald_dev_flag", id=fid, set=0)
        res = run_map(p, name)
        results.append(res)
        print("==", name, "->", res.get("result"), "rock", res.get("rock"), flush=True)
        for fr, text in (res.get("prompt") or [])[-2:]:
            print("   prompt", f"f{fr}", text[:110], flush=True)
        for fr, text in (res.get("said") or [])[-4:]:
            print("   said  ", f"f{fr}", text[:110], flush=True)
        print("   walked_onto", res.get("walked_onto"), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
