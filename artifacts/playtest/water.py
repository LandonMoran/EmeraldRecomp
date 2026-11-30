"""Where the water is, straight out of the tileset data.

Fishing needs the player standing on land with a water tile in front of them,
and bumping into the shoreline one step at a time is how the earlier attempt
burned its whole run. Every layout names its tilesets, every tileset ships
`metatile_attributes.bin`, and the low byte of each 16-bit attribute is the
metatile behaviour - so the water tiles and the land tiles next to them can be
read straight off the map.bin grid.

    >>> shore("LAYOUT_ROUTE104", near=(34, 7))
    ((33, 20), "south")

The tuple is the map tile to stand on and the side to face.
"""

import os
import re
import struct

from maps import BY_ID, Grid

ROOT = "third_party/pokeemerald"

# MB_* behaviours an Old Rod bites in. 0x10 is what Route 104's pond is made of
# and what the bite proved, 0x0F/0x11/0x14 are the pond/deep/ocean entries the
# header names; the earlier set (0x10..0x15) also pulled in waterfalls and
# puddles, whose shore tile on Route 117 is a dive spot where A does nothing.
WATER = {0x0F, 0x10, 0x11, 0x14}


def _snake(tileset):
    # gTileset_PokemonCenter -> pokemon_center
    name = tileset.split("_", 1)[-1]
    return "".join("_" + c.lower() if c.isupper() else c for c in name).lstrip("_")


def _attributes(tileset):
    """A tileset's metatile_attributes.bin, primary or secondary."""
    folder = _snake(tileset)
    for kind in ("primary", "secondary"):
        path = f"{ROOT}/data/tilesets/{kind}/{folder}/metatile_attributes.bin"
        if os.path.exists(path):
            return open(path, "rb").read()
    return b""


class Behaviours:
    def __init__(self, layout_name):
        lay = BY_ID[layout_name]
        self.primary = _attributes(lay["primary_tileset"])
        self.secondary = _attributes(lay["secondary_tileset"])

    def behaviour(self, metatile):
        raw = self.primary if metatile < 512 else self.secondary
        index = metatile if metatile < 512 else metatile - 512
        if index * 2 + 2 > len(raw):
            return 0
        return struct.unpack("<H", raw[index * 2:index * 2 + 2])[0] & 0xFF


def behaviour_of(layout_name, x, y):
    grid = Grid(layout_name)
    return Behaviours(layout_name).behaviour(grid.metatile(x, y) or 0)


def tiles_with(layout_name, behaviour_name):
    """Every tile whose metatile behaviour is the named MB_* constant."""
    names = behaviour_names()
    if behaviour_name not in names:
        raise KeyError(behaviour_name)
    want = names[behaviour_name]
    grid = Grid(layout_name)
    behav = Behaviours(layout_name)
    return [
        (x, y)
        for y in range(grid.h)
        for x in range(grid.w)
        if behav.behaviour(grid.metatile(x, y) or 0) == want
    ]


def behaviour_names():
    """MB_* name -> number, from the decomp's own enum."""
    text = open(f"{ROOT}/include/constants/metatile_behaviors.h").read()
    body = re.search(r"enum\s*\{(.*?)\};", text, re.S).group(1)
    names = []
    for entry in body.split(","):
        for line in entry.splitlines():
            line = line.split("//")[0].strip()
            if line:
                names.append(line.split("=")[0].strip())
    # The header's own numbering is one ahead of the attribute bytes: MB_VASE
    # reads 226 in the Center's data and MB_PC reads 130 in the building
    # tileset, while counting the enum entries gives 227 and 131. Shifting by
    # one matches both, so that is what the tables really hold.
    return {name: index - 1 for index, name in enumerate(names)}


def shore(layout_name, near=(0, 0)):
    """The passable tile closest to `near` that has water beside it."""
    grid = Grid(layout_name)
    behav = Behaviours(layout_name)
    water = {
        (x, y)
        for y in range(grid.h)
        for x in range(grid.w)
        if behav.behaviour(grid.metatile(x, y) or 0) in WATER
    }
    best = None
    for (x, y) in water:
        for dx, dy, side in ((0, 1, "south"), (0, -1, "north"),
                             (1, 0, "east"), (-1, 0, "west")):
            stand = (x - dx, y - dy)
            if stand in water or not grid.passable(*stand):
                continue
            distance = abs(stand[0] - near[0]) + abs(stand[1] - near[1])
            if best is None or distance < best[0]:
                best = (distance, stand, side)
    return (best[1], best[2]) if best else (None, None)
