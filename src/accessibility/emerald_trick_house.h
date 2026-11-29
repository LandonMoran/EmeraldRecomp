// emerald_trick_house.h — the two Trick House rooms whose machinery is not
// metatile behaviour.
//
// Puzzle 6 is eleven rotating gates. They are sprites, not map blocks: nothing
// is written to the grid when one turns, so the room diff in emerald_puzzle.cpp
// sees nothing and a player without sight gets "Blocked north." from a gate that
// has just spun. Puzzle 7 is rotating arrow tiles: the arrows are objects that
// slide one tile at a time when a colour button is stepped on, and the metatile
// under them is what names the colour and the direction.
//
// Both need the game's own tables, so they live here as pure data and pure
// functions that can be unit-tested with no guest attached (see
// tests/emerald_trick_house_test.cpp). Nothing here reads memory or speaks.
//
// Sources, from the pinned pret/pokeemerald revision this build uses:
//   src/rotating_gate.c  sRotatingGate_TrickHousePuzzleConfig, sRotatingGate_ArmLayout
//   src/rotating_tile_puzzle.c  MoveRotatingTileObjects (arrow order right, down,
//                               left, up; five colour rows, METATILE_ROW_WIDTH 8)
//   include/constants/metatile_labels.h  METATILE_TrickHousePuzzle_Arrow_YellowOnWhite_Right
//   data/maps/Route110_TrickHousePuzzle7/map.json  the colour buttons and their scripts

#pragma once

namespace emerald::accessibility {

// World directions in the bit order the rest of the layer uses: 0 north,
// 1 east, 2 south, 3 west.

// One rotating gate: map tile and shape. The shape is the gate's arms as drawn
// at orientation 0 (see gate_arms).
struct Gate {
    int x, y;
    int shape;
};

// The eleven gates of Trick House puzzle 6, in the engine's own order (the
// order matters: the engine keeps each gate's orientation in the temp-var byte
// array indexed by this position).
int gate_count();
const Gate* gates();

// Which way a gate's arms point right now, as a bit mask of world directions
// (bit 0 north, 1 east, 2 south, 3 west).
//
// The engine's own rule (RotatingGate_HasArm): an arm in world direction d
// comes from the shape's arm (d - orientation) mod 4. A clockwise turn is
// orientation + 1, which moves the north arm's contents to the east.
int gate_arms(int shape, int orientation);

// The five colours of puzzle 7, in the order the button scripts pass to
// MoveRotatingTileObjects.
int colour_count();
const char* colour_name(int colour);   // "yellow", "blue", "green", "purple", "red"

// A colour button: the tile it sits on and the colour group it moves. Stepping
// on one runs moverotatingtileobjects for that colour, which slides every arrow
// of that colour one tile the way the arrow points.
struct ColourButton {
    int x, y;
    int colour;
};

// The four buttons placed in Trick House puzzle 7, from that map's coord events
// and the scripts they name (YellowButton, BlueButton, GreenButton,
// PurpleButton). The red button exists in the scripts but is not placed here.
int button_count();
const ColourButton* buttons();
// The button standing on a tile, or null.
const ColourButton* button_at(int x, int y);

// A rotating arrow tile, decoded from the metatile under it.
//
// The Trick House arrow metatiles are five rows of METATILE_ROW_WIDTH (8)
// starting at METATILE_TrickHousePuzzle_Arrow_YellowOnWhite_Right (0x298); the
// first four metatiles of each row are the arrows, in the order the engine
// moves them: right, down, left, up.
struct ArrowTile {
    bool ok = false;
    int colour = 0;   // 0 yellow .. 4 red
    int dir = 0;      // 0 east, 1 south, 2 west, 3 north (the way it points)
};

ArrowTile arrow_tile(int metatile);

// "east" / "south" / "west" / "north" for ArrowTile::dir.
const char* arrow_dir_name(int dir);

}  // namespace emerald::accessibility
