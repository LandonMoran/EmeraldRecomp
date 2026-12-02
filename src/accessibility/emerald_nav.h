// emerald_nav.h — exit / door / stair awareness for the Emerald accessibility
// layer.
//
// Emerald keeps the current map's interactive geometry in the map header: a
// pointer to MapEvents in ROM, which lists warp tiles (doors, stairs, cave
// mouths) with their coordinates, elevation and destination map. Reading that
// supplies nearby destinations and their approach directions; tile behavior
// distinguishes doors, ladders and escalators when the game identifies them.
//
// The layer only READS guest memory. Nothing here writes to the game or steers
// it; announcements are spoken through the accessibility sink.

#pragma once

#include <cstdint>
#include <string>

#include "touch/emerald_guest.h"

namespace emerald::touch { struct SceneState; }

namespace emerald::accessibility {

enum class WarpKind {
    Exit, Door, Ladder, EscalatorUp, EscalatorDown, ArrowNorth, ArrowSouth,
    ArrowEast, ArrowWest, WarpPanel, Pit, Vent,
    // A floor change whose direction the game's data does not give (the
    // Abandoned Ship's outside stairs, or a destination whose map symbol has no
    // floor token). Appended so every existing enumerator keeps its value.
    Stairs
};

struct WarpInfo {
    int x = 0, y = 0;
    int elevation = 0;
    int behavior = 0;
    int warpId = 0;
    int mapGroup = -1, mapNum = -1;
    WarpKind kind = WarpKind::Exit;
    // Whether this warp changes floor, decided by the metatile behavior and the
    // destination's map symbol (classify_vertical_warp), never by elevation:
    // a cave ladder sits at the floor's own elevation and a door metatile can be
    // an escalator (Lilycove's department store is a door tile onto 2F). The
    // kind above is already the classified one, so a door-metatile escalator is
    // EscalatorUp and an undirected floor change is Stairs.
    bool stair = false;
    bool stairDirKnown = false;
};

// What sits on the tile the player is looking at. The field layer announces
// this only when the player looks at it (turns to face it, or walks up to it
// facing it), so nothing is described behind the player's back.
enum LookKind {
    LookNone = 0,
    LookDoor,
    LookStairsUp,
    LookStairsDown,
    LookStairs,     // a stair whose direction the data does not say
    LookPerson,
    LookItem,
    LookObject,
    LookReadable,   // a background event: a sign, the wall clock, the TV
    LookWarp,
};

struct NavState {
    bool ok = false;
    int x = 0, y = 0;        // player tile
    int facing = 0;          // 1..4 = south, north, west, east (pokeemerald order)
    int elevation = 0;
    int mapGroup = -1, mapNum = -1;

    int warpCount = 0;
    WarpInfo warps[255];

    // Map connections: which edge of this map walks onto another map. A town's
    // exits are not warps, so without these a player hears the geometry and
    // nothing about where the road goes.
    struct ConnEdge { int direction; int dist; int mapGroup; int mapNum; };
    int connCount = 0;
    ConnEdge conns[8];

    int nearestWarp = -1;    // index into warps, -1 when the map has none in range
    int warpDx = 0, warpDy = 0, warpDist = 0;

    // Closest non-player object event standing on the player's tile or next to
    // it (people, item balls, signs and machines that are objects).
    int npcDist = 0;         // 0 when nothing is adjacent
    int npcDx = 0, npcDy = 0;
    int npcGraphics = 0;
    bool npcIsItem = false;
    bool npcIsTrainer = false;

    // The tile directly in front of the player (facing probe).
    int lookX = 0, lookY = 0;
    int lookKind = LookNone;
    int lookGraphics = 0;
    bool lookIsTrainer = false;   // LookPerson that will challenge the player
};

// Read the player's tile and this map's warp events. Side-effect free.
bool read_nav(const emerald::guest::Mem& m, NavState* out);

// True when this map tile is a stair: a ladder/escalator behavior, or a warp
// on the tile that classify_vertical_warp calls a floor change. The footstep
// layer uses it so a step onto stairs pings instead of thudding.
bool tile_is_stairs(const emerald::guest::Mem& m, int map_x, int map_y);

// "north" / "north-east" / ... for a tile delta (screen axes: +y is south).
const char* compass(int dx, int dy);

// Facing (1..4 = south, north, west, east) to a tile step.
void facing_step(int facing, int* dx, int* dy);

// Full state as one JSON object (TCP `emerald_a11y_nav`, and the playtest bot).
std::string nav_json(const NavState& n);

// Every exit on this map, nearest first: "Exits north 4, east 7." Empty when
// the map has no warp tiles. This is Pokemon Access's warp scan (get_warps) in
// the shape our speech needs: answering "what does this room have" rather than
// only "what is the closest thing", which is what a player asks on arrival.
std::string nav_exits_line(const NavState& n);

// Per-frame announcements: map changes, approaching a door or stairs, and
// standing next to a person, item or interactive object.
void nav_frame(const emerald::touch::SceneState& scene, const emerald::guest::Mem& m);

// Forget what has been announced (called when the layer is reset/toggled).
void nav_reset();

// Ask to be told when the player reaches a tile (navigation targets: route
// steps, scripted tests, a player-set bookmark). Clears itself on arrival.
void nav_set_target(int mapGroup, int mapNum, int x, int y);
void nav_clear_target();

}  // namespace emerald::accessibility
