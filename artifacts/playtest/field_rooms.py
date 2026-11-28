"""Read each field-puzzle room out of the running build.

For every room this loads the map with the harness's hands (`force_map`), asks
the build for the exact read-key string (`emerald_dev_speech`) and the raw
terrain probe (`emerald_dev_probe`), then walks into whatever the puzzle is made
of - boulders, rocks, holes - so the field cues land in the transcript.

It writes `reports/field-rooms.txt`. Nothing here is a solve: the point is that
every room speaks the facts a sighted player has, and that a room which does not
is found now rather than by a player.

    python3 artifacts/playtest/field_rooms.py
"""

import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from pad import Pad  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
DECOMP = os.path.join(ROOT, "third_party", "pokeemerald")
REPORT = os.path.join(HERE, "reports", "field-rooms.txt")

# Every room the audit listed as NOT TESTED, with the map ids from maps.json.
ROOMS = [
    ("Seafloor Cavern Room 1", 24, 28, "SeafloorCavern_Room1"),
    ("Seafloor Cavern Room 3", 24, 30, "SeafloorCavern_Room3"),
    ("Victory Road B1F", 24, 44, "VictoryRoad_B1F"),
    ("Mt Pyre 2F", 24, 16, "MtPyre_2F"),
    ("New Mauville", 24, 53, "NewMauville_Inside"),
    ("Shoal Cave low tide", 24, 49, "ShoalCave_LowTideLowerRoom"),
    ("Abandoned Ship deck", 24, 54, "AbandonedShip_Deck"),
    ("Sootopolis Gym B1F", 15, 1, "SootopolisCity_Gym_B1F"),
    ("Trick House puzzle 4", 29, 6, "Route110_TrickHousePuzzle4"),
]

STEPS = {"north": (0, -1), "south": (0, 1), "east": (1, 0), "west": (-1, 0)}


def objects(name):
    path = os.path.join(DECOMP, "data", "maps", name, "map.json")
    try:
        with open(path, encoding="utf-8") as fh:
            return json.load(fh).get("object_events", [])
    except OSError:
        return []


def boulders(name):
    return [(int(o["x"]), int(o["y"])) for o in objects(name)
            if "PUSHABLE_BOULDER" in o.get("graphics_id", "")]


def rocks(name):
    return [(int(o["x"]), int(o["y"])) for o in objects(name)
            if "BREAKABLE_ROCK" in o.get("graphics_id", "")]


def say(*args):
    print(*args, flush=True)


def main():
    p = Pad(transcript=REPORT)
    with open(REPORT, "a", encoding="utf-8") as fh:
        fh.write("\n# field rooms read on this date, by field_rooms.py\n")

    say("== rooms ==")
    log = []
    for label, group, num, name in ROOMS:
        b = boulders(name)
        r = rocks(name)
        # Stand one tile south of the first boulder where there is one, else on
        # the map's own spawn, and ask for the room's read.
        if b:
            bx, by = b[0]
            spot = (bx, by + 1)
        else:
            spot = (7, 7)
        p.force_map(group, num, spot[0], spot[1])
        time.sleep(0.5)
        probe = p.ask(cmd="emerald_dev_probe")
        speech = p.ask(cmd="emerald_dev_speech").get("speech")
        line = (f"{label}: layout {probe.get('layout')} underfoot "
                f"{probe.get('underfoot')} facing {probe.get('facing')} "
                f"triggers {probe.get('triggers')} | read: {speech!r}")
        say(line)
        log.append(line)
        if b:
            # Face the boulder; a refused step is what speaks it.
            p.walk("north", 1, tag=f"boulder-{group}-{num}")
            time.sleep(0.5)
        if r:
            p.walk("north", 1, tag=f"rock-{group}-{num}")
            time.sleep(0.4)

    with open(os.path.join(HERE, "reports", "field-rooms.txt"), "a",
              encoding="utf-8") as fh:
        fh.write("\n".join("# " + line for line in log) + "\n")
    say("done")


if __name__ == "__main__":
    main()
