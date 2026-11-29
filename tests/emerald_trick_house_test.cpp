// tests/emerald_trick_house_test.cpp — the Trick House gate and arrow tables.
//
// Two rooms in the Trick House cannot be read off the floor: puzzle 6's gates
// are sprites whose arms spin, and puzzle 7's arrows are objects over coloured
// metatiles. Both now have spoken cues, and a wrong table entry would not look
// wrong in play — the voice would simply describe a gate that is not there, or
// call a blue arrow yellow. These cases pin the coordinates, the shapes, the
// rotation rule and the metatile rows.
#include "accessibility/emerald_trick_house.h"

#include <cstdio>
#include <cstring>

using namespace emerald::accessibility;

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

void expect_eq(int got, int want, const char* what) {
    if (got != want) {
        std::printf("FAIL %s: got %d, want %d\n", what, got, want);
        ++failures;
    }
}

void expect_str(const char* got, const char* want, const char* what) {
    if (std::strcmp(got, want) != 0) {
        std::printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got, want);
        ++failures;
    }
}

int popcount(int mask) {
    int n = 0;
    for (int i = 0; i < 4; ++i) n += (mask >> i) & 1;
    return n;
}

// sRotatingGate_TrickHousePuzzleConfig, shape+coordinate spot checks.
void test_gates() {
    expect_eq(gate_count(), 11, "eleven gates in the Trick House puzzle");
    const Gate* g = gates();
    expect(g[0].x == 14 && g[0].y == 5 && g[0].shape == 4, "gate 0 is the T1 at 14,5");
    expect(g[2].x == 6 && g[2].y == 6 && g[2].shape == 3, "gate 2 is the L4 at 6,6");
    expect(g[5].x == 9 && g[5].y == 14 && g[5].shape == 0, "gate 5 is the L1 at 9,14");
    expect(g[10].x == 10 && g[10].y == 19 && g[10].shape == 2, "gate 10 is the L3 at 10,19");
    // Positions are what the read key names, so none may be outside the room.
    for (int i = 0; i < gate_count(); ++i) {
        expect(g[i].x >= 0 && g[i].x < 15 && g[i].y >= 0 && g[i].y < 22, "gate inside the room");
        expect(g[i].shape >= 0 && g[i].shape <= 7, "gate shape in range");
    }
}

// sRotatingGate_ArmLayout: L shapes have two arms, T shapes three.
void test_arms() {
    // L1 at orientation 0 is a corner pointing north and east.
    expect_eq(gate_arms(0, 0), (1 << 0) | (1 << 1), "L1 at orientation 0 is north and east");
    // L4 is the long corner: the same two directions, the arm reaches further.
    expect_eq(gate_arms(3, 0), (1 << 0) | (1 << 1), "L4 points the same way as L1");
    // T1 at orientation 0 is north, east and south.
    expect_eq(gate_arms(4, 0), (1 << 0) | (1 << 1) | (1 << 2), "T1 is a T on three sides");
    for (int shape = 0; shape < 8; ++shape) {
        const int arms = popcount(gate_arms(shape, 0));
        if (shape < 4)
            expect_eq(arms, 2, "L shape has two arms");
        else
            expect_eq(arms, 3, "T shape has three arms");
        // Orientation only renames the directions: a quarter turn keeps the
        // same number of arms, which is what makes a spoken description stable.
        for (int o = 0; o < 4; ++o)
            expect_eq(popcount(gate_arms(shape, o)), arms, "turn keeps the arm count");
    }
}

// A clockwise turn is orientation + 1, which moves each arm one direction on:
// the arm that pointed north now points east.
void test_rotation() {
    for (int shape = 0; shape < 8; ++shape) {
        for (int o = 0; o < 4; ++o) {
            const int before = gate_arms(shape, o);
            const int after = gate_arms(shape, (o + 1) % 4);
            for (int d = 0; d < 4; ++d) {
                const bool was = ((before >> ((d + 3) % 4)) & 1) != 0;
                const bool now = ((after >> d) & 1) != 0;
                if (was != now) {
                    std::printf("FAIL rotation shape %d orientation %d direction %d\n", shape, o, d);
                    ++failures;
                }
            }
        }
    }
    // Four turns return the gate to where it started.
    for (int shape = 0; shape < 8; ++shape)
        expect_eq(gate_arms(shape, 4), gate_arms(shape, 0), "four turns is no turn");
}

// METATILE_TrickHousePuzzle_Arrow_YellowOnWhite_Right = 0x298, five colour rows
// of eight, first four metatiles in a row are the arrows.
void test_arrows() {
    ArrowTile a = arrow_tile(0x298);
    expect(a.ok && a.colour == 0 && a.dir == 0, "0x298 is the yellow arrow pointing east");
    a = arrow_tile(0x299);
    expect(a.ok && a.colour == 0 && a.dir == 1, "0x299 is the yellow arrow pointing south");
    a = arrow_tile(0x29A);
    expect(a.ok && a.colour == 0 && a.dir == 2, "0x29A is the yellow arrow pointing west");
    a = arrow_tile(0x29B);
    expect(a.ok && a.colour == 0 && a.dir == 3, "0x29B is the yellow arrow pointing north");
    a = arrow_tile(0x2A0);
    expect(a.ok && a.colour == 1 && a.dir == 0, "0x2A0 is the blue row");
    a = arrow_tile(0x2A8);
    expect(a.ok && a.colour == 2, "0x2A8 is the green row");
    a = arrow_tile(0x2B0);
    expect(a.ok && a.colour == 3, "0x2B0 is the purple row");
    a = arrow_tile(0x2B8);
    expect(a.ok && a.colour == 4 && a.dir == 0, "0x2B8 is the red row");
    a = arrow_tile(0x2BB);
    expect(a.ok && a.colour == 4 && a.dir == 3, "0x2BB is the red arrow pointing north");
    // The rest of a row is the coloured floor under the arrows, and anything
    // outside the five rows is not part of the puzzle.
    expect(!arrow_tile(0x29C).ok, "the floor after the yellow arrows is not an arrow");
    expect(!arrow_tile(0x2BC).ok, "the floor after the red arrows is not an arrow");
    expect(!arrow_tile(0x2BF).ok, "the last metatile of the red row is floor");
    expect(!arrow_tile(0x297).ok, "below the arrow section is not an arrow");
    expect(!arrow_tile(0x2C0).ok, "past the five rows is not an arrow");
    expect_str(arrow_dir_name(0), "east", "arrow direction 0");
    expect_str(arrow_dir_name(3), "north", "arrow direction 3");
}

void test_colours_and_buttons() {
    expect_eq(colour_count(), 5, "five colours, in the order the buttons pass them");
    expect_str(colour_name(0), "yellow", "colour 0");
    expect_str(colour_name(1), "blue", "colour 1");
    expect_str(colour_name(2), "green", "colour 2");
    expect_str(colour_name(3), "purple", "colour 3");
    expect_str(colour_name(4), "red", "colour 4");
    expect_eq(button_count(), 4, "four colour buttons are placed in the room");
    const ColourButton* b = button_at(8, 19);
    expect(b && b->colour == 0, "the button at 8,19 is yellow");
    b = button_at(0, 14);
    expect(b && b->colour == 1, "the button at 0,14 is blue");
    b = button_at(6, 6);
    expect(b && b->colour == 2, "the button at 6,6 is green");
    b = button_at(9, 7);
    expect(b && b->colour == 3, "the button at 9,7 is purple");
    expect(button_at(5, 5) == nullptr, "an ordinary tile is not a button");
}

}  // namespace

int main() {
    test_gates();
    test_arms();
    test_rotation();
    test_arrows();
    test_colours_and_buttons();
    if (failures == 0) std::printf("emerald_trick_house_test: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
