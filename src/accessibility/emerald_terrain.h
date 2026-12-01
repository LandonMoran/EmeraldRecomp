// emerald_terrain.h — what a metatile does to movement, and what to say about
// it.
//
// Split out of emerald_puzzle.cpp so the mapping can be unit-tested with no
// guest attached: a behaviour byte goes in, a terrain class, a jump vector and
// a spoken sentence come out. Nothing here reads memory or speaks.

#pragma once

namespace emerald::accessibility {

enum class Terrain : int {
    Plain = 0,
    Ice,              // MB_ICE
    ThinIce,          // MB_THIN_ICE: breaks under you
    CrackedIce,       // MB_CRACKED_ICE
    SlideEast,        // MB_SLIDE_*: stepping on it slides you that way
    SlideWest,
    SlideNorth,
    SlideSouth,
    CrackedFloor,     // MB_CRACKED_FLOOR (Sky Pillar)
    CrackedFloorHole, // MB_CRACKED_FLOOR_HOLE: already open
    WarpPanel,        // Mossdeep gym warp panels, Trick House floors
    Pit,              // MB_LAVARIDGE_GYM_1F_WARP: the floor gives way
    Vent,             // MB_LAVARIDGE_GYM_B1F_WARP: steam throws you back up
    // MB_JUMP_*: one-way ledges. They carry collision, so a collision-only
    // reading calls them walls, but the player jumps them from the opposite
    // side. The direction in the name is the way you jump, which is the one
    // fact a player without sight cannot otherwise get: Lavaridge's basement
    // box is entered over a ledge and there is no other door.
    LedgeEast,
    LedgeWest,
    LedgeNorth,
    LedgeSouth,
    LedgeNorthEast,
    LedgeNorthWest,
    LedgeSouthEast,
    LedgeSouthWest,
    ArrowWarp,        // directional warp arrows
    GymDoor,          // MB_PETALBURG_GYM_DOOR
    SealedDoor,       // closed Sootopolis / Sky Pillar / Trick House puzzle door
    MuddySlope,       // Mach Bike
    BumpySlope,
    Rail,
    DeepWater,
    Waterfall,
    Current,
    TrashCan,
    Sand,
    Ash,
    HotSprings,
    // MB_MT_PYRE_HOLE: the open graves on Mt Pyre. Added last so no existing
    // value shifts; a fall through one is a forced move the player cannot see
    // coming, and the tile was reading as plain ground.
    Hole,
    Count
};

// A behaviour byte (MB_*) to the terrain class the puzzle layer reasons about.
Terrain terrain_of_behavior(int behavior);

// "pit", "ledge_south", ... for diagnostics and the status payload.
const char* terrain_name(Terrain t);

// One sentence, spoken when the tile becomes the one you face or stand on.
const char* terrain_speech(Terrain t);

// What a footstep lands on. This is the one fact the game is silent about on
// every single tile: walking produces no sound of its own, so a player without
// sight cannot count steps, hear a corridor end, or notice that the ground has
// changed under them. Separated from Terrain because the puzzle layer only cares
// about ground that *does* something (ice, pits, rails), while a footstep has to
// answer for ordinary floor and grass too.
enum class StepSurface : int {
    Plain = 0,   // indoor and outdoor floor, cave rock: the default step
    Grass,       // tall / long / short grass
    Sand,        // soft sand and deep sand
    Water,       // any water you are standing on while surfing
    Ice,
    Ash,
    Count
};

// A behaviour byte (MB_*) to the surface a step lands on. Water behaviours are
// reported for completeness; the caller says Water when the player is surfing,
// because the tile does not change what surfing sounds like.
StepSurface step_surface_of_behavior(int behavior);

// "plain" / "grass" / "sand" / "water" / "ice" / "ash", for diagnostics.
const char* step_surface_name(StepSurface s);

// The eight MB_JUMP_* classes. They carry collision like a wall but are crossed
// by jumping, so nothing that only reads collision can tell them apart.
bool is_ledge(Terrain t);

// The tile delta a ledge throws you by, in map tiles: +y is south. (0, 0) for
// every terrain that is not a ledge.
void ledge_jump(Terrain t, int* jx, int* jy);

// Whether a warp is a floor change, and which way. Elevation alone is not a
// stair: it is the tile's required elevation, so a same-elevation ladder was
// announced as a door, and standing on a stair made the door beside it sound
// like stairs. Behavior and the floor token in the map symbol decide; elevation
// is only a fallback, and never for a tile the game itself calls a door.
enum class StairDir : int {
    None = 0,
    Up,
    Down,
    Unknown,   // a stair, but the data does not say which way
};

// Last `(B)?<digits>F` token in a decomp map symbol. 1F → 1, B1F → -1, none → 0.
// A symbol with no floor token is unknown, not "the same floor".
int map_floor_of_symbol(const char* symbol);

// Ladder / escalator / ship-stairs behaviors, before floor names are consulted.
StairDir stair_dir_of_behavior(int behavior);

// behavior + the two map symbols + elevations. Floor delta wins over a door-like
// behavior (the department-store escalator is a door metatile onto 2F). A
// door-like behavior with no floor delta is a door even when the elevations
// differ. Elevation 0 is never a stair by itself.
StairDir classify_vertical_warp(int behavior, const char* here_symbol,
                                const char* dest_symbol, int warp_elev,
                                int player_elev);

}  // namespace emerald::accessibility
