"""Walk a room whose route is blocked by Strength boulders.

A boulder is an object event, not a map block. The layout grid calls the tile it
stands on walkable, so a plain pathfinder plans straight through it and then the
game refuses the step - which is exactly what stopped Trick House puzzle 4 at
(8,3): the boulder at (9,3) was pinned against the pillar at (10,3), and the plan
kept asking for a push that cannot happen.

So the search here is the puzzle, not the grid: a state is (player tile, boulder
tiles), a move is a step, and a step into a boulder is a push that only exists
when the tile behind the boulder is free. Breadth-first, fewest pushes first in
effect, on the map data. The plan is then driven on the pad one press at a time
and re-read from the live object table, so a boulder that moved (or a trainer who
wandered into the way) is seen rather than assumed.

Test hands only: `force_map` puts the player at the room's entrance and the
Strength flag is set where the party menu would set it - both disclosed.
"""

import argparse
import json
import os
import sys
import time
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import party  # noqa: E402
import party_build  # noqa: E402
from maps import Grid  # noqa: E402
from pad import Pad  # noqa: E402
from gym_walker import here  # noqa: E402

DIRS = {"north": (0, -1), "south": (0, 1), "east": (1, 0), "west": (-1, 0)}
GFX_BOULDER = 87          # OBJ_EVENT_GFX_PUSHABLE_BOULDER
GFX_ROCK = 86             # OBJ_EVENT_GFX_BREAKABLE_ROCK
GFX_TREE = 82             # OBJ_EVENT_GFX_CUTTABLE_TREE

HM_STRENGTH = 342
FLAG_USE_STRENGTH = 0x889
FLAG_BADGE_HEAT = 0x86A


def say(*args):
    print(*args, flush=True)


def same_map_warps(map_json):
    """Trick House rooms that join themselves with warps (puzzle 7's chain).

    A warp's dest_warp_id is the index of the destination map's own warp list,
    and for a room that warps to itself that list is the one right here.
    """
    data = json.load(open(map_json))
    warps = data.get("warp_events") or []
    here = data.get("id")
    tiles = [(w["x"], w["y"]) for w in warps]
    out = {}
    for i, w in enumerate(warps):
        # Only a warp that names this same map is a chain link; the entrance and
        # exit warps also carry a dest_warp_id, but it indexes another map's list.
        if w.get("dest_map") != here:
            continue
        dest = int(w.get("dest_warp_id", -1))
        if 0 <= dest < len(tiles) and tiles[dest] != tiles[i]:
            out[tiles[i]] = tiles[dest]
    return out


class Room:
    """The static floor plus whatever objects the caller says are solid."""

    def __init__(self, grid, solid=(), warps=None):
        self.grid = grid
        self.solid = set(solid)
        self.warps = dict(warps or {})

    def walkable(self, x, y):
        if (x, y) in self.solid:
            return False
        return self.grid.passable(x, y)

    def plan(self, start, goal, boulders, limit=400000):
        """Fewest pushes to a state where the player stands on `goal`.

        Returns a list of directions, or None. Boulders are the only movable
        thing: a push is a step into a boulder with a free tile behind it.
        """
        boulders = frozenset(boulders)
        if start == goal:
            return []
        seen = {(start, boulders): None}
        q = deque([(start, boulders)])
        while q:
            pos, stones = q.popleft()
            if len(seen) > limit:
                return None
            for d, (dx, dy) in DIRS.items():
                nxt = (pos[0] + dx, pos[1] + dy)
                if nxt in stones:
                    behind = (nxt[0] + dx, nxt[1] + dy)
                    if behind in stones or not self.walkable(*behind):
                        continue
                    state = (nxt, frozenset((stones - {nxt}) | {behind}))
                else:
                    if not self.walkable(*nxt):
                        continue
                    state = (self.warps.get(nxt, nxt), stones)
                if state in seen:
                    continue
                seen[state] = ((pos, stones), d)
                if state[0] == goal:
                    moves = []
                    cur = state
                    while seen[cur] is not None:
                        prev, move = seen[cur]
                        moves.append(move)
                        cur = prev
                    moves.reverse()
                    return moves
                q.append(state)
        return None


def prepare(p, group, num, x, y, give_strength=True):
    """Test hands: heal, teach the move, hold the HM and badge, land at the door.

    The Heat Badge is what makes the game offer STRENGTH at all
    (`CheckPartyMove` fails without it), and `FLAG_SYS_USE_STRENGTH` is cleared
    by every map load, so the order is: save edits, map load, then the flag.
    """
    party.boost(p)
    for slot in (0, 1):
        try:
            party_build.set_moves(p, slot, ["cut", "surf", "strength", "rock_smash"])
        except SystemExit:
            pass
    if give_strength:
        p.ask(cmd="emerald_dev_give", item=HM_STRENGTH, qty=1)
        p.ask(cmd="emerald_dev_flag", id=FLAG_BADGE_HEAT, set=1)
    p.force_map(group, num, x, y)
    time.sleep(0.6)
    if give_strength:
        p.ask(cmd="emerald_dev_flag", id=FLAG_USE_STRENGTH, set=1)
        p.frames(20)


def live_state(p):
    """Player tile, boulders and everything else that blocks, read from the game."""
    tile = here(p)
    boulders, people = set(), set()
    for gfx, x, y in p.objects():
        if gfx == GFX_BOULDER:
            boulders.add((x, y))
        elif gfx in (GFX_ROCK, GFX_TREE):
            # A rock or a tree is broken in place, so it is not an obstacle to
            # route around; it is a press the caller handles.
            continue
        else:
            people.add((x, y))
    people.discard(tile)
    return tile, boulders, people


def fight(p, limit=280):
    """Win whatever is on screen. A trainer on the route sees the player first.

    A trainer's line of sight runs a script first: for the first few presses the
    scene still reads `overworld` while the intro line prints, and only then does
    the battle take the pad. So keep pressing while the scene says battle, while
    a box is open, or while nothing has moved yet - and stop once the player is
    back on the field and free (a wall refusal must not eat 280 presses).
    """
    start = here(p)
    presses = 0
    while presses < limit:
        st = p.status()
        busy = (st.get("scene") == "battle" or st.get("box_open") or
                st.get("box"))
        if not busy and (here(p) != start or presses > 12):
            break
        p.confirm(40)
        presses += 1
        p.flush_speech(f"battle{presses}")
    if presses:
        p.say("battle", f"{presses} presses, scene {p.status().get('scene')}")
    return presses


def answer_prompt(p, tag):
    """A boulder's STRENGTH question: first press closes the text, next says YES."""
    for i in range(8):
        p.confirm(40)
        time.sleep(0.1)
        p.flush_speech(f"{tag}-ask{i + 1}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--layout", required=True, help="LAYOUT_* name of the room")
    ap.add_argument("--map-json", default="",
                    help="the map's map.json, to read same-map warp chains")
    ap.add_argument("--group", type=int, required=True)
    ap.add_argument("--num", type=int, required=True)
    ap.add_argument("--start", required=True, help="x,y the tester's hands drop the player on")
    ap.add_argument("--goal", required=True, help="x,y to stand on")
    ap.add_argument("--read", default="", help="x,y of a sign to face and read at the goal")
    ap.add_argument("--face", default="", help="direction to face for --read")
    ap.add_argument("--report", required=True)
    ap.add_argument("--no-strength", action="store_true")
    ap.add_argument("--resume", action="store_true",
                    help="do not reload or re-prepare; walk from where the player is")
    ap.add_argument("--max-steps", type=int, default=400)
    args = ap.parse_args()

    start = tuple(int(v) for v in args.start.split(","))
    goal = tuple(int(v) for v in args.goal.split(","))
    grid = Grid(args.layout)
    room = Room(grid, warps=same_map_warps(args.map_json) if args.map_json else None)

    p = Pad(transcript=args.report)
    if not args.resume:
        prepare(p, args.group, args.num, start[0], start[1],
                give_strength=not args.no_strength)
    tile, boulders, people = live_state(p)
    p.say("start", f"at {tile}, {len(boulders)} boulders, {len(people)} people")
    p.flush_speech("arrive")

    refusals = {}
    stuck = set()      # tiles this run refused three times: solid for the plan
    for step_no in range(args.max_steps):
        fight(p)
        if tile == goal:
            break
        room.solid = people | stuck
        moves = room.plan(tile, goal, boulders)
        if not moves:
            p.say("plan", f"no route from {tile} to {goal}")
            break
        moved, o = p.step(moves[0], settle=95)
        if not moved:
            # A push animates the boulder before the player takes the tile it
            # left, so a short settle reads the old position and calls a good
            # push a refusal.
            p.frames(80)
            moved = here(p) != tile
        p.flush_speech(f"w{step_no + 1}")
        after = here(p)
        if after == tile and p.scene() == "battle":
            fight(p)
            after = here(p)
            moved = after != tile
        if after == tile:
            # A boulder that asks its own question freezes the field until the
            # text is closed and YES is chosen; then the same press pushes it.
            message = p.ask(cmd="emerald_a11y_status").get("message") or ""
            if "STRENGTH" in message or "boulder" in message:
                p.say("prompt", message)
                answer_prompt(p, f"w{step_no + 1}")
                moved, o = p.step(moves[0], settle=120)
                p.flush_speech(f"w{step_no + 1}b")
                after = here(p)
            if after == tile:
                # Something the plan believed free is not: a person walked in, a
                # trainer's line of sight started a battle, or a boulder we
                # thought we moved is still here. Re-read and replan - and when
                # the same press keeps refusing, treat the tile as solid for the
                # rest of the plan instead of asking it forever.
                p.say("refused", f"{moves[0]} from {tile} ({message})")
                key = (tile, moves[0])
                refusals[key] = refusals.get(key, 0) + 1
                if refusals[key] >= 3:
                    dx, dy = DIRS[moves[0]]
                    stuck.add((tile[0] + dx, tile[1] + dy))
                tile, boulders, people = live_state(p)
                continue
        # A push moves both: re-read the board rather than tracking it.
        tile, boulders, people = live_state(p)
        p.say("step", f"({tile[0]},{tile[1]}) facing {o['facing']}")
    p.say("end", f"at {tile}, goal {goal}")

    if args.read and tile == goal:
        rx, ry = (int(v) for v in args.read.split(","))
        face = args.face or "north"
        for _ in range(2):
            p.step(face, settle=60)
            p.flush_speech("read-turn")
            p.confirm(60)
            p.flush_speech("read")
            time.sleep(0.4)
    p.flush_speech("final")
    return 0 if tile == goal else 1


if __name__ == "__main__":
    sys.exit(main())
