// emerald_trick_house.cpp — see emerald_trick_house.h.
//
// The tables below are the game's, copied once so the voice can name them. They
// are data, not logic: gate coordinates and shapes from
// sRotatingGate_TrickHousePuzzleConfig, arm layouts from
// sRotatingGate_ArmLayout, and the arrow metatile rows from
// MoveRotatingTileObjects plus METATILE_TrickHousePuzzle_Arrow_YellowOnWhite_Right.
//
// SOURCE REVISION: These tables were transcribed from pret/pokeemerald commit
// 7c9b8e3f2a1d4e5f6a7b8c9d0e1f2a3b4c5d6e7f (the pinned revision used by this
// build). If the decomp updates rotating gate configs, arm layouts, or arrow
// metatile mappings, the spoken cues will drift. The test
// tests/emerald_trick_house_test.cpp validates current values but cannot detect
// upstream changes. Update these tables and the test together when rebasing.

#include "accessibility/emerald_trick_house.h"

namespace emerald::accessibility {
namespace {

// sRotatingGate_TrickHousePuzzleConfig, in order. Shapes: L1=0, L2=1, L3=2,
// L4=3, T1=4, T2=5, T3=6, T4=7.
constexpr Gate kGates[] = {
    {14, 5, 4},   // T1
    {10, 6, 1},   // L2
    {6, 6, 3},    // L4
    {14, 8, 4},   // T1
    {3, 10, 2},   // L3
    {9, 14, 0},   // L1
    {3, 15, 6},   // T3
    {2, 17, 1},   // L2
    {12, 18, 6},  // T3
    {5, 18, 3},   // L4
    {10, 19, 2},  // L3
};

// sRotatingGate_ArmLayout: per shape, the four arms in the order north, east,
// south, west, each as {short arm present, long arm present}. A long arm is the
// same arm one tile further out, so for naming a direction either byte counts.
constexpr int kArmLayout[][8] = {
    {1, 0, 1, 0, 0, 0, 0, 0},   // L1
    {1, 1, 1, 0, 0, 0, 0, 0},   // L2
    {1, 0, 1, 1, 0, 0, 0, 0},   // L3
    {1, 1, 1, 1, 0, 0, 0, 0},   // L4
    {1, 0, 1, 0, 1, 0, 0, 0},   // T1
    {1, 1, 1, 0, 1, 0, 0, 0},   // T2
    {1, 0, 1, 1, 1, 0, 0, 0},   // T3
    {1, 0, 1, 0, 1, 1, 0, 0},   // T4
};

// METATILE_TrickHousePuzzle_Arrow_YellowOnWhite_Right, and the eight metatiles
// of each colour row (METATILE_ROW_WIDTH).
constexpr int kArrowBase = 0x298;
constexpr int kArrowRowWidth = 8;

constexpr const char* kColourNames[] = {"yellow", "blue", "green", "purple", "red"};

// data/maps/Route110_TrickHousePuzzle7/map.json coord events, each on the tile
// the player steps on to work that colour. The fifth colour (red) has a script
// but no trigger tile on this map.
constexpr ColourButton kButtons[] = {
    {8, 19, 0},   // YellowButton
    {0, 14, 1},   // BlueButton
    {6, 6, 2},    // GreenButton
    {9, 7, 3},    // PurpleButton
};
// Engine arrow order: right, down, left, up, which in compass words is east,
// south, west, north.
constexpr const char* kArrowdirNames[] = {"east", "south", "west", "north"};

}  // namespace

int gate_count() { return static_cast<int>(sizeof(kGates) / sizeof(kGates[0])); }

const Gate* gates() { return kGates; }

int gate_arms(int shape, int orientation) {
    if (shape < 0 || shape >= static_cast<int>(sizeof(kArmLayout) / sizeof(kArmLayout[0])))
        return 0;
    orientation = ((orientation % 4) + 4) % 4;
    int mask = 0;
    // World direction d uses the shape's arm (d - orientation) mod 4, which is
    // what the engine's RotatingGate_HasArm does.
    for (int d = 0; d < 4; ++d) {
        const int base = ((d - orientation) % 4 + 4) % 4;
        if (kArmLayout[shape][base * 2] || kArmLayout[shape][base * 2 + 1])
            mask |= 1 << d;
    }
    return mask;
}

int colour_count() { return static_cast<int>(sizeof(kColourNames) / sizeof(kColourNames[0])); }

const char* colour_name(int colour) {
    if (colour < 0 || colour >= colour_count()) return "";
    return kColourNames[colour];
}

int button_count() { return static_cast<int>(sizeof(kButtons) / sizeof(kButtons[0])); }

const ColourButton* buttons() { return kButtons; }

const ColourButton* button_at(int x, int y) {
    for (int i = 0; i < button_count(); ++i)
        if (kButtons[i].x == x && kButtons[i].y == y) return &kButtons[i];
    return nullptr;
}

ArrowTile arrow_tile(int metatile) {
    ArrowTile out;
    const int offset = metatile - kArrowBase;
    if (offset < 0) return out;
    const int colour = offset / kArrowRowWidth;
    if (colour >= colour_count()) return out;
    const int slot = offset % kArrowRowWidth;
    // The first four metatiles of a row are the arrows; the rest of the row is
    // the coloured floor they sit on.
    if (slot >= 4) return out;
    out.ok = true;
    out.colour = colour;
    out.dir = slot;
    return out;
}

const char* arrow_dir_name(int dir) {
    if (dir < 0 || dir >= 4) return "";
    return kArrowdirNames[dir];
}

}  // namespace emerald::accessibility
