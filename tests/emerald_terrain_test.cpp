// tests/emerald_terrain_test.cpp — the behaviour-byte to terrain mapping.
//
// This is the table that decides whether a tile is a wall, a door, or a lift,
// and for ledges it also decides which way you jump. A ledge that is mapped one
// entry off still looks like a ledge and still has a plausible sentence, so
// nothing in play announces the mistake: the player just finds that the door
// they were told to jump is not there. These cases pin every direction, both
// halves of it (the terrain class and the jump vector), and the words that go
// with them.
#include "accessibility/emerald_terrain.h"

#include <cstdio>
#include <cstring>
#include <string>

using emerald::accessibility::StepSurface;
using emerald::accessibility::Terrain;
using emerald::accessibility::is_ledge;
using emerald::accessibility::step_surface_name;
using emerald::accessibility::step_surface_of_behavior;
using emerald::accessibility::ledge_jump;
using emerald::accessibility::terrain_name;
using emerald::accessibility::terrain_of_behavior;
using emerald::accessibility::terrain_speech;
using emerald::accessibility::StairDir;
using emerald::accessibility::classify_vertical_warp;
using emerald::accessibility::map_floor_of_symbol;
using emerald::accessibility::stair_dir_of_behavior;

namespace {

int failures = 0;

// MB_JUMP_* from include/constants/metatile_behaviors.h, in the header's order.
struct Ledge {
    int behavior;
    Terrain terrain;
    const char* name;
    int jx, jy;              // the step a jump takes you, in map tiles
    const char* direction;   // the word the sentence must carry
};

const Ledge kLedges[] = {
    {0x38, Terrain::LedgeEast, "ledge_east", 1, 0, "east"},
    {0x39, Terrain::LedgeWest, "ledge_west", -1, 0, "west"},
    {0x3A, Terrain::LedgeNorth, "ledge_north", 0, -1, "north"},
    {0x3B, Terrain::LedgeSouth, "ledge_south", 0, 1, "south"},
    {0x3C, Terrain::LedgeNorthEast, "ledge_north_east", 1, -1, "north-east"},
    {0x3D, Terrain::LedgeNorthWest, "ledge_north_west", -1, -1, "north-west"},
    {0x3E, Terrain::LedgeSouthEast, "ledge_south_east", 1, 1, "south-east"},
    {0x3F, Terrain::LedgeSouthWest, "ledge_south_west", -1, 1, "south-west"},
};

void expect(bool ok, const char* what, const char* detail) {
    if (ok) return;
    std::printf("FAIL: %s (%s)\n", what, detail);
    ++failures;
}

void expect_terrain(int behavior, Terrain want, const char* detail) {
    const Terrain got = terrain_of_behavior(behavior);
    if (got != want) {
        std::printf("FAIL: behaviour 0x%02X -> %s, wanted %s\n", behavior,
                    terrain_name(got), terrain_name(want));
        ++failures;
    }
}

}  // namespace

int main() {
    for (const Ledge& l : kLedges) {
        const char* detail = l.name;
        expect_terrain(l.behavior, l.terrain, detail);

        expect(is_ledge(l.terrain), "is_ledge", detail);
        expect(is_ledge(terrain_of_behavior(l.behavior)),
               "is_ledge(terrain_of_behavior)", detail);

        int jx = 99, jy = 99;
        ledge_jump(l.terrain, &jx, &jy);
        if (jx != l.jx || jy != l.jy) {
            std::printf("FAIL: ledge_jump(%s) = (%d,%d), wanted (%d,%d)\n", l.name, jx,
                        jy, l.jx, l.jy);
            ++failures;
        }

        expect(std::strcmp(terrain_name(l.terrain), l.name) == 0, "terrain_name",
               detail);

        // The sentence has to name the way you jump, and only that way: a
        // copy-pasted "south" in the north case reads as a working cue.
        const char* speech = terrain_speech(l.terrain);
        expect(speech != nullptr && speech[0] != '\0', "terrain_speech empty", detail);
        if (speech) {
            // The whole sentence, not a substring: cardinals live inside the
            // diagonal words ("north" in "north-east"), so a contains() check
            // cannot tell a copied phrase from the right one.
            const std::string want =
                std::string("A ledge. Jump ") + l.direction + " to cross it.";
            if (want != speech) {
                std::printf("FAIL: terrain_speech(%s) = \"%s\", wanted \"%s\"\n",
                            l.name, speech, want.c_str());
                ++failures;
            }
        }
    }

    // The two Lavaridge tiles keep their own classes; ledges must not have
    // swallowed them, and they must not claim to be jumpable.
    expect_terrain(0x68, Terrain::Pit, "MB_LAVARIDGE_GYM_1F_WARP");
    expect_terrain(0x29, Terrain::Vent, "MB_LAVARIDGE_GYM_B1F_WARP");
    expect(std::strcmp(terrain_name(Terrain::Pit), "pit") == 0, "pit name", "");
    expect(std::strcmp(terrain_name(Terrain::Vent), "vent") == 0, "vent name", "");
    expect(!is_ledge(Terrain::Pit), "pit is not a ledge", "");
    expect(!is_ledge(Terrain::Vent), "vent is not a ledge", "");
    expect(!is_ledge(Terrain::Plain), "plain is not a ledge", "");

    int jx = 99, jy = 99;
    ledge_jump(Terrain::Pit, &jx, &jy);
    expect(jx == 0 && jy == 0, "pit has no jump vector", "");

    // Ordinary ground stays ordinary: every unremarkable behaviour the layer
    // might meet must not become a ledge.
    expect_terrain(0x00, Terrain::Plain, "MB_NORMAL");
    expect_terrain(0x40, Terrain::Plain, "MB_UNUSED_40");

    // ── Footstep surfaces ────────────────────────────────────────────────
    // A step cue is the only sound the layer makes several times a second, so a
    // wrong row here is loud: grass that sounds like stone removes the whole
    // point of walking by ear. Each family is pinned, and ordinary ground must
    // stay Plain rather than being swept into a surface by a loose match.
    struct StepCase { int behavior; StepSurface surface; const char* name; };
    const StepCase kSteps[] = {
        {0x00, StepSurface::Plain, "plain"},      // MB_NORMAL
        {0x02, StepSurface::Grass, "grass"},      // MB_TALL_GRASS
        {0x03, StepSurface::Grass, "grass"},      // MB_LONG_GRASS
        {0x07, StepSurface::Grass, "grass"},      // MB_SHORT_GRASS
        {0x09, StepSurface::Grass, "grass"},      // MB_LONG_GRASS_SOUTH_EDGE
        {0x06, StepSurface::Sand, "sand"},        // MB_DEEP_SAND
        {0x21, StepSurface::Sand, "sand"},        // MB_SAND
        {0x10, StepSurface::Water, "water"},      // MB_POND_WATER
        {0x11, StepSurface::Water, "water"},      // MB_INTERIOR_DEEP_WATER
        {0x12, StepSurface::Water, "water"},      // MB_DEEP_WATER
        {0x13, StepSurface::Water, "water"},      // MB_WATERFALL
        {0x14, StepSurface::Water, "water"},      // MB_SOOTOPOLIS_DEEP_WATER
        {0x15, StepSurface::Water, "water"},      // MB_OCEAN_WATER
        {0x20, StepSurface::Ice, "ice"},          // MB_ICE
        {0x26, StepSurface::Ice, "ice"},          // MB_THIN_ICE
        {0x27, StepSurface::Ice, "ice"},          // MB_CRACKED_ICE
        {0x24, StepSurface::Ash, "ash"},          // MB_ASH_GRASS
    };
    for (const StepCase& c : kSteps) {
        const StepSurface got = step_surface_of_behavior(c.behavior);
        if (got != c.surface) {
            std::printf("FAIL: step surface for 0x%02X = %s, wanted %s\n", c.behavior,
                        step_surface_name(got), c.name);
            ++failures;
        }
    }
    // Every surface answers with a name, or a diagnostic would read "(null)".
    for (int i = 0; i < static_cast<int>(StepSurface::Count); ++i) {
        const char* name = step_surface_name(static_cast<StepSurface>(i));
        if (!name || !name[0]) {
            std::printf("FAIL: step surface %d has no name\n", i);
            ++failures;
        }
    }
    // An unremarkable cave/indoor byte stays plain: the cue set must not grow a
    // special sound for ground that is simply ground.
    expect(step_surface_of_behavior(0x08) == StepSurface::Plain, "MB_CAVE is plain",
           "0x08");

    // ── Stairs versus doors ──────────────────────────────────────────────
    // Elevation used to be the whole test, which called a same-elevation ladder
    // a door and a door beside a stair a flight of stairs. These pin the bytes
    // real maps use.
    auto stair = [](int behavior, const char* here, const char* dest, int warp_elev,
                    int player_elev) {
        return classify_vertical_warp(behavior, here, dest, warp_elev, player_elev);
    };
    expect(map_floor_of_symbol(nullptr) == 0, "null symbol has no floor", "");
    expect(map_floor_of_symbol("PetalburgCity") == 0, "a town has no floor", "");
    expect(map_floor_of_symbol("PetalburgCity_PokemonCenter_1F") == 1, "1F", "");
    expect(map_floor_of_symbol("GraniteCave_B1F") == -1, "B1F", "");
    expect(map_floor_of_symbol("LilycoveCity_DepartmentStore_2F") == 2, "2F", "");
    expect(map_floor_of_symbol("ShoalCave_LowTideStairsRoom") == 0,
           "StairsRoom is not a floor token", "");
    expect(stair_dir_of_behavior(0x6A) == StairDir::Up, "up escalator", "");
    expect(stair_dir_of_behavior(0x6B) == StairDir::Down, "down escalator", "");
    expect(stair_dir_of_behavior(0x61) == StairDir::Unknown, "ladder", "");
    expect(stair_dir_of_behavior(0x65) == StairDir::None, "exit mat is not stairs", "");

    expect(stair(0x6A, "PetalburgCity_PokemonCenter_1F", "PetalburgCity_PokemonCenter_2F",
                 4, 4) == StairDir::Up,
           "escalator is up even when elevations match", "");
    expect(stair(0x61, "GraniteCave_1F", "GraniteCave_B1F", 3, 3) == StairDir::Down,
           "same-elevation ladder follows the floor token", "");
    expect(stair(0x61, "ShoalCave_LowTideStairsRoom", "ShoalCave_LowTideIceRoom", 3, 3) ==
               StairDir::Unknown,
           "ladder with no floor token is still stairs", "");
    expect(stair(0x60, "LilycoveCity_DepartmentStore_1F",
                 "LilycoveCity_DepartmentStore_2F", 0, 3) == StairDir::Up,
           "door metatile onto another floor is stairs", "");
    expect(stair(0x65, "PetalburgCity_PokemonCenter_1F", "PetalburgCity", 3, 4) ==
               StairDir::None,
           "a door beside a stair is still a door", "");
    expect(stair(0x65, "PetalburgCity_PokemonCenter_1F", "PetalburgCity", 3, 3) ==
               StairDir::None,
           "same-elevation exit mat is a door", "");
    expect(stair(0x08, "MtPyre_1F", "MtPyre_Summit", 4, 3) == StairDir::Up,
           "non-door elevation fallback still climbs", "");
    expect(stair(0x00, "PetalburgCity", "PetalburgCity_Gym", 0, 3) == StairDir::None,
           "elevation 0 is not a stair by itself", "");

    if (failures == 0) {
        std::printf("emerald_terrain_test: all checks passed\n");
        return 0;
    }
    std::printf("emerald_terrain_test: %d failure(s)\n", failures);
    return 1;
}
