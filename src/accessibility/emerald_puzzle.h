// emerald_puzzle.h — reusable puzzle awareness for the Emerald accessibility
// layer.
//
// Emerald's gyms and dungeons are not menus: their affordances are terrain
// (ice, cracked floors, warp panels) and geometry that changes while you stand
// in the room (Mauville's barriers, Fortree's turnstiles, Petalburgh's doors,
// Mossdeep's statues). A sighted player reads all of that off the screen. This
// module gives the voice the same three facts, from the game's own data:
//
//   1. What the tile you face or stand on is, from the metatile behavior byte
//      the engine itself uses for movement (MapGridGetMetatileBehaviorAt).
//      Behaviors are the game's constants, not per-gym guesses, so every map
//      gets the same reading for free.
//   2. When the room's walkable geometry changes, by diffing the packed map
//      grid the engine renders from (gBackupMapLayout, which the map scripts
//      rewrite with `setmetatile`). That is what makes a switch press audible
//      without knowing which switch it was.
//   3. When the game moves the player without input — an ice slide, a warp
//      panel, a fall — so a forced move cannot silently relocate the player.
//
// Everything here READS guest memory. Nothing is written and no guest function
// is called. Announcements are deliberately sparse: ordinary ground, ordinary
// objects and ordinary walking stay silent.

#pragma once

#include <cstdint>
#include <string>

#include "accessibility/emerald_terrain.h"
#include "touch/emerald_guest.h"

namespace emerald::touch { struct SceneState; }

namespace emerald::accessibility {

struct PuzzleState {
    bool ok = false;
    int mapGroup = -1, mapNum = -1;
    int x = 0, y = 0;               // player map tile (SaveBlock1.pos)
    Terrain underfoot = Terrain::Plain;
    Terrain facing = Terrain::Plain;
    int coordEventCount = 0;        // trigger tiles on this map
    int triggerDist = -1;           // nearest one, Manhattan (-1 = none)
    int triggerDx = 0, triggerDy = 0;
    bool onTrigger = false;         // standing on a trigger tile
    bool triggerRaised = false;     // the nearest trigger is impassable (a raised
                                    // switch; a flat one can be stepped on)
    int changedBlocks = 0;          // geometry diff on the latest settled frame
    int openedBlocks = 0, closedBlocks = 0;
    int totalChanges = 0;           // how many times this map's room has changed
    int lastMoveTiles = 0;          // last forced (input-free) move
    bool puzzleMap = false;         // this map's geometry has changed once
    // MAP_TYPE_INDOOR, from the map header. A coord-event tile is a floor
    // mechanism indoors (a gym plate, a Trick House tile, a pit) and a story
    // trigger outdoors (a cutscene, a push-back gate), so the map type is what
    // separates "Puzzle. Plate seven steps north." from a route that merely has
    // a script on it. puzzle_frame has always used this rule; the read key did
    // not, which is why ordinary routes and towns read as puzzle rooms.
    bool indoor = false;

    // Passability of the four neighbouring tiles. This is the same fact the
    // layer speaks as "Blocked east." when a step is refused, so a harness can
    // route a maze without guessing and without reading anything the player
    // cannot hear.
    bool openN = false, openE = false, openS = false, openW = false;
    // How far each open way runs before the floor stops, counted on the grid and
    // capped at 9. "Open east" says a step is possible, not that the corridor
    // goes anywhere; a blind player has no way to draw the room otherwise.
    int freeN = 0, freeE = 0, freeS = 0, freeW = 0;
    // The RTC hour and minute, -1 when the clock reads nonsense. Some rooms and
    // encounters differ by time of day and nothing said what time it was.
    int clockHour = -1, clockMinute = -1;

    // Neighbouring tiles that an object event stands on: bit 0 north, 1 east,
    // 2 south, 3 west. An object is not in the map grid, so a passability read
    // alone calls its tile open while the game refuses the step - and in
    // Mossdeep the objects ARE the maze, because a switch slides the statues.
    // `statueMask` is the subset whose graphics is the gym/Trick House statue.
    int objectMask = 0;
    int statueMask = 0;
    // Which kind of object is in each direction, so the read key can say
    // boulder / rock / tree / item / trainer instead of calling them all people.
    int boulderMask = 0, rockMask = 0, treeMask = 0, itemMask = 0, trainerMask = 0;

    // Sootopolis's ice. `var ICE_STEP_COUNT` counts the steps walked on the ice
    // slab and the map script opens a staircase at 8, 28 and 67; before this the
    // player could not tell how close the next one was.
    int iceSteps = 0;     // 0 when this map has no ice counter running
    int iceNext = 0;      // the next staircase age (8/28/67), 0 past the last

    // How the player is moving: 0 on foot, 1 Mach Bike, 2 Acro Bike, 3 surfing,
    // 4 diving. Sky Pillar's cracked floor breaks under a slow step and its
    // rails only answer the Mach Bike, so on that map the ride is half the fact
    // and the floor alone cannot say whether a step will be survived.
    int bike = 0;

    // Trick House puzzle maps (group 29, nums 3..10) and the raw state of
    // that puzzle's own VAR_TRICK_HOUSE_PUZZLE_N_STATE; 0 means untouched.
    int trickState = 0;

    // Trick House puzzle 6 (rotating gates). A gate is a sprite and turning one
    // rewrites no metatile, so none of the facts above can describe it.
    // `gateMask` has a bit per direction the gate stands in; `gateArms[d]` is
    // that gate's arms as a bit mask of world directions (bit 0 north).
    int gateMask = 0;
    int gateArms[4] = {0, 0, 0, 0};

    // Trick House puzzle 7 (rotating arrows and colour buttons). The arrow tile
    // in front (or underfoot) is named by its metatile: -1 when there is none.
    int arrowColour = -1, arrowDir = -1;   // dir 0 east, 1 south, 2 west, 3 north
    int buttonColour = -1;                 // colour button underfoot, -1 none

    // Field moves the bag actually holds, for the terrains that need one: water
    // is not a wall, and "you need Surf" without "you have it" leaves the
    // player to guess whether the way on is open.
    bool hasSurf = false;
    bool hasWaterfall = false;
    bool hasSurfBadge = false;
    bool hasWaterfallBadge = false;

    // Neighbouring tiles that are ledges: bit 0 north, 1 east, 2 south, 3 west.
    // A ledge is blocked to walk into but crossable by jumping, so it is the
    // one blocked direction the read key must not call a wall.
    int ledgeMask = 0;

    // The grid those answers came from, and the raw blocks, for diagnosing a
    // read that disagrees with the game.
    int gridWidth = 0, gridHeight = 0;
    unsigned gridBlocks = 0;
    unsigned blockN = 0, blockE = 0, blockS = 0, blockW = 0;
};

// Read terrain, triggers and the local geometry snapshot. Side-effect free.
bool read_puzzle(const emerald::guest::Mem& m, PuzzleState* out);

// Tile of every statue on the current map, from SaveBlock1's object templates -
// the array MoveRotatingTileObjects reads and rewrites. The object-event table
// only holds what is near the camera, so reading that made a switch look like it
// moved statues that never moved, and hid the ones that did.
int puzzle_statues(const emerald::guest::Mem& m, int* xs, int* ys, int max);

// Probes for the object puzzles. A Strength boulder or a Rock Smash rock is an
// object event, not a map block, so what will happen to it is read from the
// tiles around it and from the bag: whether the tile behind it is open, a hole
// or a wall, and whether the HM that acts on it is carried.
bool map_tile_open(const emerald::guest::Mem& m, int x, int y);
int map_block(const emerald::guest::Mem& m, int x, int y);   // raw map block, u16
int map_behavior(const emerald::guest::Mem& m, int x, int y);
// The same block out of the current map header's own layout (the ROM copy,
// never touched by setmetatile). Comparing the two is how a stale backup grid
// is caught: after a map change they must describe the same room.
int map_block_rom(const emerald::guest::Mem& m, int x, int y);
bool map_tile_hole(const emerald::guest::Mem& m, int x, int y);
bool bag_has_tmhm(const emerald::guest::Mem& m, int itemId);
// A field move needs the HM, the badge and a party member that knows it. The
// badge is a save-block flag, and the gym badges are the only thing a checkpoint
// can be missing while the bag already holds the HM.
bool has_badge(const emerald::guest::Mem& m, int flagId);
// SaveBlock1's flag bank, the one FlagGet reads. Named for the badges because
// that was the first use; any FLAG_* id works.
bool flag_set(const emerald::guest::Mem& m, int flagId);
// Metatile behavior byte at a map tile (MB_*). MB_NORMAL when the layout is
// not readable. The navigation layer classifies stairs from this; it used to
// be trapped in this file's anonymous namespace, so a ladder read as a door.
int metatile_behavior_at(const emerald::guest::Mem& m, int x, int y);
// FLAG_SYS_SHOAL_TIDE = SYSTEM_FLAGS (0x860) + 0x3A; set means high tide.
constexpr int kFlagShoalTide = 0x89A;
// FLAG_BADGE01_GET .. FLAG_BADGE08_GET, consecutive from 0x867.
constexpr int kBadgeStone = 0x867;   // badge 1, Roxanne: Cut
constexpr int kBadgeDynamo = 0x869;  // badge 3, Wattson: Rock Smash
constexpr int kBadgeHeat = 0x86A;    // badge 4, Flannery: Strength
constexpr int kBadgeBalance = 0x86B; // badge 5, Norman: Surf
constexpr int kBadgeRain = 0x86E;    // badge 8, Juan: Waterfall, Dive

// Full state as one JSON object (dev diagnostics; not spoken).
std::string puzzle_json(const PuzzleState& p);

// One sentence for the read key, for the puzzles that cannot be understood a
// step at a time: where the nearest trigger tile is, whether it is raised or
// flat, and which of the four ways out of this tile are open. Empty when this
// map has no puzzle, so an ordinary field reads exactly as it always did.
//
// Mauville Gym is the case that asked for it: four floor switches, only one of
// them flat at a time, and a beam maze that redraws when the map reloads. Being
// told "Plate two steps west, raised. Open north and south." is the difference
// between exploring and guessing.
std::string puzzle_context_speech(const PuzzleState& p);

// Per-frame announcements. `host_keys` is the pad's own active-low key mask for
// this frame, used only to tell a player-driven walk from a forced move.
void puzzle_frame(const emerald::touch::SceneState& scene, const emerald::guest::Mem& m,
                  std::uint16_t host_keys);

void puzzle_reset();

}  // namespace emerald::accessibility
