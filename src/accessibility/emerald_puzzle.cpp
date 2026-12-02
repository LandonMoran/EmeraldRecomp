// emerald_puzzle.cpp — see emerald_puzzle.h.
//
// Addresses and struct offsets come from the pinned pokemerald revision the
// rest of the layer uses (src/touch/emerald_guest.h):
//
//   gMapHeader             MapHeader    @0x02037318
//     +0x00                const struct MapLayout *mapLayout
//     +0x04                const struct MapEvents *events
//   struct MapLayout       width s32 @0, height s32 @4, border * @8,
//                          map * @0x0C, primaryTileset * @0x10,
//                          secondaryTileset * @0x14
//   struct Tileset         ... metatileAttributes * @0x10
//   struct MapEvents       coordEventCount u8 @2, coordEvents * @0x0C
//   struct CoordEvent      s16 x, s16 y, u8 elevation, (pad), u16 trigger,
//                          u16 index, const u8 *script          (16 bytes)
//   gBackupMapLayout       s32 width @+0, s32 height @+4, u16 *map @+8
//                          (@0x03005DC0) — the live, script-editable grid.
//   Map grid block         bits 0-9 metatile, 10-11 collision, 12-15 elevation
//   Metatile attribute     bits 0-7 behavior, 12-15 layer type
//
// The grid comes from the header's live layout, with the backup copy taking
// over whenever it describes the same map. Both halves matter: the backup is
// what makes a switch press visible (map scripts change the room with
// `setmetatile`, which writes that copy), and the header is what keeps the
// report honest on a map nothing has rewritten yet, where the backup still
// holds the previous room and every tile of this one looks walkable.

#include "emerald_puzzle.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "emerald_a11y.h"   // speak_now
#include "emerald_cues.h"   // play_cue: footsteps and the wall bump
#include "emerald_nav.h"    // compass, facing_step
#include "accessibility/emerald_trick_house.h"   // gates, arrow tiles, colour buttons
#include "touch/emerald_guest.h"
#include "touch/emerald_scene.h"   // SceneKind / SceneState
#include "touch/emerald_touch.h"   // core().synth.idle()

namespace emerald::accessibility {
namespace {

namespace addr = emerald::guest::addr;
using emerald::guest::Mem;

constexpr std::uint32_t kBackupMapLayout = 0x03005DC0;
constexpr std::uint32_t kMapLayoutPtr = 0x00;
constexpr std::uint32_t kMapEventsPtr = 0x04;
constexpr std::uint32_t kMapEventsCoordCount = 0x02;
constexpr std::uint32_t kMapEventsCoordEvents = 0x0C;

constexpr std::uint32_t kLayoutMap = 0x0C;
constexpr std::uint32_t kLayoutPrimary = 0x10;
constexpr std::uint32_t kLayoutSecondary = 0x14;
constexpr std::uint32_t kTilesetAttributes = 0x10;
constexpr int kPrimaryMetatiles = 512;

constexpr std::uint32_t kEventSize = 0x24;      // struct ObjectEvent
constexpr std::uint32_t kEventCoords = 0x10;
constexpr std::uint32_t kEventGraphics = 0x05;
constexpr std::uint32_t kEventMapNum = 0x09;
constexpr std::uint32_t kEventMapGroup = 0x0A;
constexpr int kEventCount = 16;
constexpr int kStatueGraphics = 224;            // OBJ_EVENT_GFX_TRICK_HOUSE_STATUE

// SaveBlock1.objectEventTemplates: 64 x 0x18, the array the puzzle itself
// walks. MoveRotatingTileObjects reads and rewrites *these* x/y values, so this
// is the board - the object-event table only holds the statues near the camera,
// which made the spawned set look like the whole puzzle.
constexpr std::uint32_t kSb1Templates = 0xC70;
constexpr int kTemplateCount = 64;
// Object graphics the field names by kind. The read key used to fold all of
// them into "Person", so a boulder in the way read as somebody standing there.
constexpr int kBoulderGraphics = 87;   // OBJ_EVENT_GFX_PUSHABLE_BOULDER
constexpr int kRockGraphics = 86;      // OBJ_EVENT_GFX_BREAKABLE_ROCK
constexpr int kTreeGraphics = 82;      // OBJ_EVENT_GFX_CUTTABLE_TREE
constexpr int kItemGraphics = 59;      // OBJ_EVENT_GFX_ITEM_BALL
constexpr std::uint32_t kEventTrainerType = 0x07;
constexpr std::uint32_t kTemplateSize = 0x18;
constexpr std::uint32_t kTemplateGraphics = 0x01;
constexpr std::uint32_t kTemplateX = 0x04;
constexpr std::uint32_t kTemplateY = 0x06;

// SaveBlock1.vars[VAR_ICE_STEP_COUNT - VAR_0x4000]: 0x139C + 0x22 * 2.
constexpr std::uint32_t kVarIceStepCount = 0x13E0;
// SaveBlock1.vars[VAR_TEMP_0 - VAR_0x4000]: the vars bank starts at VAR_0x4000.
// The rotating gates keep their orientations as bytes here, indexed by gate id
// (RotatingGate_GetGateOrientation casts the VAR_TEMP_0 pointer to u8*).
constexpr std::uint32_t kVarVars = 0x139C;

constexpr std::uint32_t kCoordEventSize = 16;
constexpr int kCoordEventMax = 64;

constexpr int kMapOffset = 7;          // object events are stored +7
constexpr int kMapOffsetW = kMapOffset * 2 + 1;   // gBackupMapLayout padding
constexpr int kMapOffsetH = kMapOffset * 2;
constexpr int kScanRadius = 8;         // geometry window: 17 x 17 tiles
constexpr int kSettleFrames = 20;      // frames of standing still before a diff

// ── Metatile behaviors (include/constants/metatile_behaviors.h) ───────────
// Only the fallback lives here now: the behaviour -> terrain table, the ledge
// jump vectors and the sentences are in emerald_terrain.cpp so they can be
// tested without a guest.
constexpr int kMbNormal = 0x00;
// MB_JUMP_EAST..MB_JUMP_SOUTHWEST are 0x38..0x3F, in the header's order.

// ── Grid ─────────────────────────────────────────────────────────────────

struct Grid {
    bool ok = false;
    int width = 0, height = 0;
    std::uint32_t blocks = 0;   // EWRAM pointer to the u16 grid
    // The engine's own working copy (gBackupMapLayout) pads the map by
    // MAP_OFFSET on the west/north, so a tile's index is (x + off_x, y + off_y)
    // in a grid MAP_OFFSET_W/MAP_OFFSET_H wider and taller than the map.
    int off_x = 0, off_y = 0;
};

Grid grid_of(const Mem& m) {
    Grid g;
    // The map the player is actually on comes from the header. The backup copy
    // is left over from whatever map was loaded before until a script rewrites
    // the room, so reading it first reported another map's size and made every
    // tile look walkable.
    const std::uint32_t layout = m.u32(addr::gMapHeader + kMapLayoutPtr);
    if (layout >= 0x08000000u) {
        g.width = static_cast<int>(m.u32(layout));
        g.height = static_cast<int>(m.u32(layout + 4));
        g.blocks = m.u32(layout + 12);   // MapLayout.map, after border
    }
    // setmetatile (gym beams, turnstiles, statues) writes into the backup copy,
    // so take its block pointer once it describes the same map. The header's
    // layout usually still points at the ROM original, which never sees those
    // writes.
    //
    // The backup is not the same shape as the map. The engine copies the map
    // into a padded buffer (MAP_OFFSET tiles on the west and north, and one
    // extra column east) so a screenful near the edge still reads sensible
    // neighbours, and it stores width + MAP_OFFSET_W by height + MAP_OFFSET_H.
    // Comparing it against the unpadded size rejected every map, fell back to
    // the ROM copy, and made the beams in Mauville Gym look like they never
    // moved — the plates fired and nothing was spoken.
    const int backup_w = static_cast<int>(m.u32(kBackupMapLayout));
    const int backup_h = static_cast<int>(m.u32(kBackupMapLayout + 4));
    const std::uint32_t backup_blocks = m.u32(kBackupMapLayout + 8);
    if (backup_w == g.width + kMapOffsetW && backup_h == g.height + kMapOffsetH &&
        backup_blocks >= 0x02000000u && backup_blocks < 0x02040000u) {
        // Dimensions alone cannot tell two rooms of the same size apart, and a
        // map load that happens outside a warp (a harness writing the save
        // block) leaves the previous room's blocks in the backup. Sky Pillar's
        // 14x14 floors hit exactly that: standing on 2F, the backup still held
        // 1F, so every tile read as plain ground. The header's layout is the
        // ROM original for this map, so sample a spread of tiles and only trust
        // the backup when it agrees about most of them - a room a script has
        // rewritten differs in a few tiles, another room differs in most.
        const std::uint32_t rom_map = m.u32(layout + 12);
        int same = 0, seen = 0;
        if (g.width > 0 && g.height > 0 && rom_map >= 0x08000000u &&
            rom_map < 0x0A000000u) {
            for (int i = 0; i < 32; ++i) {
                const int sx = (i * 7) % g.width;
                const int sy = (i * 5) % g.height;
                const std::uint16_t rom =
                    m.u16(rom_map + static_cast<std::uint32_t>((sy * g.width + sx) * 2));
                const std::uint16_t bak = m.u16(
                    backup_blocks +
                    static_cast<std::uint32_t>(((sy + kMapOffset) * backup_w +
                                                (sx + kMapOffset)) * 2));
                ++seen;
                if (rom == bak) ++same;
            }
        }
        if (seen == 0 || same * 2 >= seen) {
            g.blocks = backup_blocks;
            g.width = backup_w;
            g.height = backup_h;
            g.off_x = kMapOffset;
            g.off_y = kMapOffset;
        }
    }
    // Map data can live in EWRAM (a map a script has rewritten) or in ROM (the
    // original; the gym reads straight out of ROM because nothing has written
    // to it yet). Requiring EWRAM here made every tile on a ROM-backed map look
    // walkable, which is exactly the map a beam maze is built on.
    const bool readable_map = (g.blocks >= 0x02000000u && g.blocks < 0x02040000u) ||
                              (g.blocks >= 0x08000000u && g.blocks < 0x0A000000u);
    g.ok = g.width > 0 && g.width <= 512 && g.height > 0 && g.height <= 512 &&
           readable_map;
    return g;
}

std::uint16_t block_at(const Mem& m, const Grid& g, int x, int y) {
    if (!g.ok || x < 0 || y < 0) return 0x03FF;
    const int gx = x + g.off_x, gy = y + g.off_y;
    if (gx < 0 || gy < 0 || gx >= g.width || gy >= g.height) return 0x03FF;
    return m.u16(g.blocks + static_cast<std::uint32_t>((gy * g.width + gx) * 2));
}

bool passable_block(std::uint16_t block) {
    return (block & 0x0C00) == 0;
}

// Two hole behaviors matter to a boulder: Mt Pyre's open hole and the hole a
// cracked Sky Pillar tile leaves behind. Both drop whatever steps on them.
constexpr int kMbMtPyreHole = 0x0F;
constexpr int kMbCrackedFloorHole = 0x66;

// SaveBlock1's variable block. VAR_xxxx is a u16 at kVarBase + (id & 0x3FFF)*2
// - the same arithmetic the engine's VarGet uses.
constexpr std::uint32_t kVarBase = 0x139C;
int var_u16(const Mem& m, int id) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return 0;
    const std::uint32_t at =
        sb1 + kVarBase + static_cast<std::uint32_t>((id & 0x3FFF) * 2);
    return m.u16(at);
}


// Metatile behavior of a map tile, through the map's own tilesets. Returns
// MB_NORMAL when the layout is not readable (before the first map load).
int behavior_at(const Mem& m, int x, int y) {
    const Grid g = grid_of(m);
    const std::uint16_t block = block_at(m, g, x, y);
    if (block == 0x03FF) return kMbNormal;      // MAPGRID_UNDEFINED
    const int metatile = block & 0x03FF;
    const std::uint32_t layout = m.u32(addr::gMapHeader + kMapLayoutPtr);
    if (layout < 0x08000000u) return kMbNormal;
    const std::uint32_t tileset = m.u32(layout + (metatile < kPrimaryMetatiles
                                                      ? kLayoutPrimary
                                                      : kLayoutSecondary));
    if (tileset < 0x08000000u) return kMbNormal;
    const std::uint32_t attributes = m.u32(tileset + kTilesetAttributes);
    if (attributes < 0x08000000u) return kMbNormal;
    const int index = metatile < kPrimaryMetatiles ? metatile
                                                   : metatile - kPrimaryMetatiles;
    return m.u16(attributes + static_cast<std::uint32_t>(index * 2)) & 0xFF;
}


// The way a ledge throws you. Cardinally simple; the diagonals are the same
// step plus a corner.


// ── Player ───────────────────────────────────────────────────────────────

struct Player {
    bool ok = false;
    int mapGroup = -1, mapNum = -1;
    int x = 0, y = 0;        // map tile (SaveBlock1.pos: what the map grid uses)
    int facing = 0;          // 1 south, 2 north, 3 west, 4 east
    int elevation = 0;
};

Player read_player(const Mem& m) {
    Player p;
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return p;
    p.x = m.s16(sb1 + 0x00);
    p.y = m.s16(sb1 + 0x02);
    p.mapGroup = m.u8(sb1 + 0x04);
    p.mapNum = m.u8(sb1 + 0x05);
    const int id = m.u8(addr::gPlayerAvatar + 5);
    if (id < 16) {
        const std::uint32_t o = addr::gObjectEvents + static_cast<std::uint32_t>(id) * 0x24;
        p.facing = m.u8(o + 0x18) & 0x0F;
        p.elevation = m.u8(o + 0x0B) & 0x0F;
    }
    p.ok = true;
    return p;
}

// Objects on the four tiles next to the player. Only active, on-screen, non-
// player objects on this map count; their coords are map tiles + MAP_OFFSET.
// Statues come from the template array instead (see puzzle_statues), so a
// statue the camera has not spawned yet is still a wall the read knows about.
struct Objects {
    int mask = 0;      // bit 0 north, 1 east, 2 south, 3 west
    int statue = 0;
    // What kind of thing is in each direction. A boulder, a rock, a tree, an
    // item ball and a trainer are all different offers to the player, so the
    // read key names them instead of calling every one of them a person.
    int boulder = 0, rock = 0, tree = 0, item = 0, trainer = 0;
};

Objects neighbour_objects(const Mem& m, const Player& p) {
    Objects o;
    int sx[kTemplateCount];
    int sy[kTemplateCount];
    const int statues = puzzle_statues(m, sx, sy, kTemplateCount);
    for (int i = 0; i < statues; ++i) {
        const int dx = sx[i] - p.x;
        const int dy = sy[i] - p.y;
        int bit = -1;
        if (dx == 0 && dy == -1) bit = 0;
        else if (dx == 1 && dy == 0) bit = 1;
        else if (dx == 0 && dy == 1) bit = 2;
        else if (dx == -1 && dy == 0) bit = 3;
        if (bit < 0) continue;
        o.mask |= 1 << bit;
        o.statue |= 1 << bit;
    }
    for (int i = 0; i < kEventCount; ++i) {
        const std::uint32_t e = addr::gObjectEvents + i * kEventSize;
        if ((m.u8(e) & 0x01) == 0) continue;       // inactive slot
        if ((m.u8(e + 1) & 0x60) != 0) continue;   // invisible / off-screen
        if ((m.u8(e + 2) & 0x01) != 0) continue;   // the player
        if (m.u8(e + kEventMapNum) != p.mapNum) continue;
        if (m.u8(e + kEventMapGroup) != p.mapGroup) continue;
        const int dx = m.s16(e + kEventCoords) - kMapOffset - p.x;
        const int dy = m.s16(e + kEventCoords + 2) - kMapOffset - p.y;
        int bit = -1;
        if (dx == 0 && dy == -1) bit = 0;
        else if (dx == 1 && dy == 0) bit = 1;
        else if (dx == 0 && dy == 1) bit = 2;
        else if (dx == -1 && dy == 0) bit = 3;
        if (bit < 0) continue;
        o.mask |= 1 << bit;
        const int gfx = m.u8(e + kEventGraphics);
        if (gfx == kBoulderGraphics) o.boulder |= 1 << bit;
        else if (gfx == kRockGraphics) o.rock |= 1 << bit;
        else if (gfx == kTreeGraphics) o.tree |= 1 << bit;
        else if (gfx == kItemGraphics) o.item |= 1 << bit;
        else if (m.u8(e + kEventTrainerType) != 0) o.trainer |= 1 << bit;
    }
    return o;
}

// ── Triggers (coord events) ──────────────────────────────────────────────

struct Trigger {
    int x = 0, y = 0, elevation = 0;
    std::uint16_t var = 0;   // the variable the trigger compares
};

// A coord event is a floor mechanism only when it fires off one of the game's
// TEMP vars (VAR_TEMP_0..15, 0x4000..0x400F): gym plates, Trick House tiles and
// pits all use one, because the value is scratch state that the map owns. Story
// triggers use save vars (the truck uses VAR_LITTLEROOT_INTRO_STATE 0x4092), and
// naming those as plates made an ordinary room announce a puzzle.
bool trigger_is_mechanism(const Trigger& t) {
    return t.var >= 0x4000 && t.var <= 0x400F;
}

int read_triggers(const Mem& m, Trigger* out, int max) {
    const std::uint32_t events = m.u32(addr::gMapHeader + kMapEventsPtr);
    if (events < 0x08000000u || !m.ptr(events, 0x14)) return 0;
    const int count = std::min<int>(m.u8(events + kMapEventsCoordCount), kCoordEventMax);
    const std::uint32_t table = m.u32(events + kMapEventsCoordEvents);
    if (count <= 0 || table < 0x08000000u) return 0;
    // A pointer above 0x08000000 is not necessarily inside the ROM image. A
    // corrupt header used to read zero bytes from unmapped space and invent a
    // trigger at (0,0), which turned ordinary rooms into puzzles. Validate the
    // whole bounded table before trusting any entry.
    if (!m.ptr(table, static_cast<std::size_t>(count) * kCoordEventSize)) return 0;
    int n = 0;
    for (int i = 0; i < count && n < max; ++i) {
        const std::uint32_t c = table + static_cast<std::uint32_t>(i) * kCoordEventSize;
        Trigger t;
        t.x = m.s16(c);
        t.y = m.s16(c + 2);
        t.elevation = m.u8(c + 4);
        // struct CoordEvent: x(0) y(2) elevation(4) pad(5) trigger(6) index(8)
        // script(0x0C), 16 bytes in ROM.
        t.var = m.u16(c + 6);
        if (!trigger_is_mechanism(t)) continue;
        out[n++] = t;
    }
    return n;
}

// ── Trick House 6 and 7 helpers ──────────────────────────────────────────

// The metatile id under a tile, which is where an arrow tile's colour and
// direction live: they are not behaviours, so the terrain table cannot see them.
int metatile_at(const Mem& m, int x, int y) {
    const Grid g = grid_of(m);
    if (!g.ok) return -1;
    return static_cast<int>(block_at(m, g, x, y) & 0x03FF);
}

// One gate's orientation, out of the temp-var byte array the engine keeps it in.
int gate_orientation(const Mem& m, int gateId) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return 0;
    return m.u8(sb1 + kVarVars + static_cast<std::uint32_t>(gateId));
}

// ── Announcement state ───────────────────────────────────────────────────

struct Tracker {
    int frame = 0;
    bool have_map = false;
    int mapGroup = -1, mapNum = -1;

    bool have_pos = false;
    int last_x = 0, last_y = 0;
    int still = 0;                 // consecutive frames with no movement

    bool have_snapshot = false;
    int snap_x = 0, snap_y = 0;
    std::vector<std::uint16_t> snapshot;

    int announced_underfoot = -1;   // Terrain value last spoken for the tile
    int announced_underfoot_x = -999, announced_underfoot_y = -999;
    int announced_facing = -1;
    int announced_facing_x = -999, announced_facing_y = -999;

    int forced_tiles = 0;
    int forced_dx = 0, forced_dy = 0;
    int forced_idle = 0;

    // Trick House puzzle 6: the orientation byte of every gate, so a turn is a
    // change in a value the engine itself keeps. Puzzle 7: the arrow tile and
    // the colour button last described, so each is spoken once.
    int gate_orient[16] = {0};
    bool have_gate = false;
    int arrow_x = -999, arrow_y = -999, arrow_colour = -1, arrow_dir = -1;
    int button_x = -999, button_y = -999;

    bool puzzle_map = false;        // this map is indoors and has puzzle affordances
    bool indoor = false;            // map header's MAP_TYPE_INDOOR for this map
    int trigger_notice_x = -999, trigger_notice_y = -999;
    // Latest nearest-trigger reading, so the read key can describe it.
    int trigger_dist = -1, trigger_dx = 0, trigger_dy = 0;
    bool trigger_on = false, trigger_raised = false;
    int underfoot_notice_x = -999, underfoot_notice_y = -999;
    int hazard_x = -999, hazard_y = -999;   // last pit/vent announced
    int ledge_x = -999, ledge_y = -999;     // last ledge announced

    int last_opened = 0, last_closed = 0, last_changed = 0;
    int total_changes = 0;   // room changes seen on this map (diagnostics)
    int last_move_tiles = 0;
    unsigned stone_hash = 0;         // statue tiles, so a switch that moves only
    bool have_stone = false;         // them is still audible
    int stone_frame = -1000;
    unsigned puzzle_object_hash = 0; // non-statue puzzle objects (turnstiles, barriers)
    bool have_puzzle_objects = false;
    int puzzle_object_frame = -1000;
    int ice_steps = -1;

    // Refused steps: a press that ends without the player leaving the tile.
    bool press_active = false;
    int press_x = 0, press_y = 0;      // the direction that was pressed
    bool press_moved = false;
    int block_dx = 0, block_dy = 0;    // the last refused direction, spoken
    int block_x = -999, block_y = -999;
    int block_value = -1;
};
Tracker g_t;

void snapshot_window(const Mem& m, const Player& p) {
    g_t.snapshot.clear();
    const Grid g = grid_of(m);
    if (!g.ok) {
        g_t.have_snapshot = false;
        return;
    }
    g_t.snapshot.reserve((2 * kScanRadius + 1) * (2 * kScanRadius + 1));
    for (int dy = -kScanRadius; dy <= kScanRadius; ++dy)
        for (int dx = -kScanRadius; dx <= kScanRadius; ++dx)
            g_t.snapshot.push_back(block_at(m, g, p.x + dx, p.y + dy));
    g_t.snap_x = p.x;
    g_t.snap_y = p.y;
    g_t.have_snapshot = true;
}

void reset_map_state() {
    g_t.have_snapshot = false;
    g_t.snapshot.clear();
    g_t.announced_underfoot = -1;
    g_t.announced_facing = -1;
    g_t.announced_underfoot_x = g_t.announced_underfoot_y = -999;
    g_t.announced_facing_x = g_t.announced_facing_y = -999;
    g_t.forced_tiles = 0;
    g_t.forced_dx = g_t.forced_dy = 0;
    g_t.forced_idle = 0;
    g_t.puzzle_map = false;
    g_t.indoor = false;
    g_t.trigger_notice_x = g_t.trigger_notice_y = -999;
    g_t.underfoot_notice_x = g_t.underfoot_notice_y = -999;
    g_t.have_gate = false;
    g_t.arrow_x = g_t.arrow_y = -999;
    g_t.arrow_colour = g_t.arrow_dir = -1;
    g_t.button_x = g_t.button_y = -999;
    g_t.last_opened = g_t.last_closed = g_t.last_changed = 0;
    g_t.last_move_tiles = 0;
    g_t.stone_hash = 0;
    g_t.have_stone = false;
    g_t.stone_frame = -1000;
    g_t.puzzle_object_hash = 0;
    g_t.have_puzzle_objects = false;
    g_t.puzzle_object_frame = -1000;
    g_t.ice_steps = -1;
    g_t.press_active = false;
    g_t.press_moved = false;
    g_t.block_dx = g_t.block_dy = 0;
    g_t.block_x = g_t.block_y = -999;
    g_t.block_value = -1;
}

}  // namespace



int puzzle_statues(const Mem& m, int* xs, int* ys, int max) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return 0;
    int n = 0;
    for (int i = 0; i < kTemplateCount && n < max; ++i) {
        const std::uint32_t t = sb1 + kSb1Templates + static_cast<std::uint32_t>(i) * kTemplateSize;
        if (m.u8(t + kTemplateGraphics) != kStatueGraphics) continue;
        xs[n] = m.s16(t + kTemplateX);
        ys[n] = m.s16(t + kTemplateY);
        ++n;
    }
    return n;
}

bool map_tile_open(const Mem& m, int x, int y) {
    const Grid g = grid_of(m);
    const std::uint16_t block = block_at(m, g, x, y);
    return block != 0x03FFu && passable_block(block);
}

int map_behavior(const Mem& m, int x, int y) {
    return behavior_at(m, x, y);
}

int map_block(const Mem& m, int x, int y) {
    const Grid g = grid_of(m);
    return static_cast<int>(block_at(m, g, x, y));
}

int map_block_rom(const Mem& m, int x, int y) {
    const std::uint32_t layout = m.u32(addr::gMapHeader + kMapLayoutPtr);
    if (layout < 0x08000000u) return -1;
    const int w = static_cast<int>(m.u32(layout + 0x00));
    const int h = static_cast<int>(m.u32(layout + 0x04));
    const std::uint32_t map = m.u32(layout + 0x0C);
    if (x < 0 || y < 0 || x >= w || y >= h) return -1;
    if (map < 0x08000000u || map >= 0x0A000000u) return -1;
    return m.u16(map + static_cast<std::uint32_t>((y * w + x) * 2));
}

bool map_tile_hole(const Mem& m, int x, int y) {
    const int b = behavior_at(m, x, y);
    return b == kMbMtPyreHole || b == kMbCrackedFloorHole;
}

bool bag_has_tmhm(const Mem& m, int itemId) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return false;
    for (int i = 0; i < 64; ++i) {
        const std::uint32_t slot =
            sb1 + addr::kBagTmHm + static_cast<std::uint32_t>(i) * 4;
        const int id = m.u16(slot);
        if (id == 0) break;   // the pocket is a fixed array, ITEM_NONE ends it
        if (id == itemId) return true;
    }
    return false;
}

bool flag_set(const Mem& m, int flagId) {
    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u || flagId < 0) return false;
    // SaveBlock1.flags, the same bank the engine's FlagGet indexes.
    const std::uint32_t at =
        sb1 + 0x1270 + static_cast<std::uint32_t>(flagId / 8);
    return (m.u8(at) & (1u << (flagId & 7))) != 0;
}

bool has_badge(const Mem& m, int flagId) { return flag_set(m, flagId); }

bool read_puzzle(const Mem& m, PuzzleState* out) {
    if (!out) return false;
    PuzzleState& p = *out;
    p = PuzzleState{};
    const Player pl = read_player(m);
    if (!pl.ok) return false;
    p.ok = true;
    p.mapGroup = pl.mapGroup;
    p.mapNum = pl.mapNum;
    p.x = pl.x;
    p.y = pl.y;
    p.underfoot = terrain_of_behavior(behavior_at(m, pl.x, pl.y));
    // gPlayerAvatar.flags bit 1 is the Mach Bike, bit 2 the Acro Bike, bit 3
    // surfing, bit 4 diving; the engine sets exactly one of them.
    const int avatar_flags = m.u8(addr::gPlayerAvatar);
    p.bike = (avatar_flags & 0x02) ? 1
             : (avatar_flags & 0x04) ? 2
             : (avatar_flags & 0x08) ? 3
             : (avatar_flags & 0x10) ? 4
                                    : 0;
    p.hasSurf = bag_has_tmhm(m, 341);        // HM03 Surf
    p.hasWaterfall = bag_has_tmhm(m, 345);   // HM07 Waterfall
    p.hasSurfBadge = has_badge(m, kBadgeBalance);
    p.hasWaterfallBadge = has_badge(m, kBadgeRain);
    p.trickState = (p.mapGroup == 29 && p.mapNum >= 3 && p.mapNum <= 10)
                       ? var_u16(m, 0x40AB + (p.mapNum - 3))
                       : 0;
    int fx = 0, fy = 0;
    facing_step(pl.facing, &fx, &fy);
    p.facing = terrain_of_behavior(behavior_at(m, pl.x + fx, pl.y + fy));
    // The game's own view of the map: MAP_TYPE_INDOOR. Anything that has to
    // tell a floor mechanism from a story trigger asks this, never a map id.
    p.indoor = m.u8(addr::gMapHeader + 0x17) == 8;

    // Trick House 6 (gates) and 7 (arrows, colour buttons). Neither is visible
    // to the reading above: a gate is a sprite the grid never mentions, and an
    // arrow's colour and direction are in the metatile under the object rather
    // than in its behaviour byte.
    if (p.mapGroup == 29 && (p.mapNum == 8 || p.mapNum == 9)) {
        if (p.mapNum == 8) {
            static const int kDx[4] = {0, 1, 0, -1};
            static const int kDy[4] = {-1, 0, 1, 0};
            for (int i = 0; i < gate_count(); ++i) {
                const Gate& g = gates()[i];
                for (int d = 0; d < 4; ++d) {
                    if (g.x != pl.x + kDx[d] || g.y != pl.y + kDy[d]) continue;
                    p.gateMask |= 1 << d;
                    p.gateArms[d] = gate_arms(g.shape, gate_orientation(m, i));
                }
            }
        } else {
            ArrowTile ahead = arrow_tile(metatile_at(m, pl.x + fx, pl.y + fy));
            if (!ahead.ok) ahead = arrow_tile(metatile_at(m, pl.x, pl.y));
            if (ahead.ok) {
                p.arrowColour = ahead.colour;
                p.arrowDir = ahead.dir;
            }
            if (const ColourButton* b = button_at(pl.x, pl.y)) p.buttonColour = b->colour;
        }
    }

    Trigger triggers[kCoordEventMax];
    const int count = read_triggers(m, triggers, kCoordEventMax);
    p.coordEventCount = count;
    int best = 1 << 30;
    for (int i = 0; i < count; ++i) {
        // The engine fires a coord event when its elevation equals the player's
        // or is ELEVATION_TRANSITION, which is 0 (include/global.fieldmap.h),
        // not 3. Comparing only against the player's elevation hid exactly the
        // triggers a puzzle needs. 3 (ELEVATION_DEFAULT) is also accepted here
        // as a hint widening: plates are authored at the usual ground elevation
        // and the player may be reading from a neighbouring tile whose
        // elevation differs. That only decides which plate is *described*; the
        // game's own gate is unchanged.
        if (triggers[i].elevation != 0 && triggers[i].elevation != 3 &&
            triggers[i].elevation != pl.elevation)
            continue;
        const int dx = triggers[i].x - pl.x;
        const int dy = triggers[i].y - pl.y;
        const int d = std::abs(dx) + std::abs(dy);
        if (d < best) {
            best = d;
            p.triggerDist = d;
            p.triggerDx = dx;
            p.triggerDy = dy;
        }
    }
    p.onTrigger = best == 0;

    const Grid grid = grid_of(m);
    p.gridWidth = grid.width;
    p.gridHeight = grid.height;
    p.gridBlocks = grid.ok ? grid.blocks : 0;
    if (grid.ok && p.triggerDist > 0) {
        // A raised switch is solid and a pressed one is flat, so passability is
        // exactly the state a sighted player sees on the pillar.
        p.triggerRaised = !passable_block(static_cast<std::uint16_t>(
            block_at(m, grid, pl.x + p.triggerDx, pl.y + p.triggerDy)));
    }
    if (grid.ok) {
        p.blockN = block_at(m, grid, pl.x, pl.y - 1);
        p.blockE = block_at(m, grid, pl.x + 1, pl.y);
        p.blockS = block_at(m, grid, pl.x, pl.y + 1);
        p.blockW = block_at(m, grid, pl.x - 1, pl.y);
        // MAPGRID_UNDEFINED (0x03FF) is what the grid returns past the map edge,
        // and its collision bits are zero, so a naive passability test calls the
        // wall of the world "open" while the game refuses the step. The read key
        // has to agree with the refusal it sits next to.
        auto open_way = [](unsigned b) {
            return b != 0x03FFu && passable_block(static_cast<std::uint16_t>(b));
        };
        p.openN = open_way(p.blockN);
        p.openE = open_way(p.blockE);
        p.openS = open_way(p.blockS);
        p.openW = open_way(p.blockW);
        // How far each open way runs. A step being possible is not a room: the
        // read key could say "Open east" while the corridor ended one tile in,
        // and a sighted player gets the shape from the screen.
        //
        // A run stops at anything that will refuse the step, not just at walls:
        // a person, a boulder or a statue stands on a tile the grid calls open,
        // so a count drawn from the grid alone claimed a clear corridor through
        // them. Objects are map tiles + MAP_OFFSET; statues come from the
        // template array, because the object table only holds what is near the
        // camera and a statue off-screen is still on its tile.
        {
            int sx[kTemplateCount];
            int sy[kTemplateCount];
            const int statue_n = puzzle_statues(m, sx, sy, kTemplateCount);
            auto solid_at = [&](int x, int y) {
                for (int k = 0; k < statue_n; ++k)
                    if (sx[k] == x && sy[k] == y) return true;
                for (int k = 0; k < kEventCount; ++k) {
                    const std::uint32_t e =
                        addr::gObjectEvents + static_cast<std::uint32_t>(k) * kEventSize;
                    if ((m.u8(e) & 0x01) == 0) continue;       // inactive slot
                    if ((m.u8(e + 1) & 0x60) != 0) continue;   // invisible / off-screen
                    if ((m.u8(e + 2) & 0x01) != 0) continue;   // the player
                    if (m.u8(e + kEventMapNum) != pl.mapNum) continue;
                    if (m.u8(e + kEventMapGroup) != pl.mapGroup) continue;
                    if (m.s16(e + kEventCoords) - kMapOffset == x &&
                        m.s16(e + kEventCoords + 2) - kMapOffset == y)
                        return true;
                }
                return false;
            };
            static const int kDx[4] = {0, 1, 0, -1};
            static const int kDy[4] = {-1, 0, 1, 0};
            int* lens[4] = {&p.freeN, &p.freeE, &p.freeS, &p.freeW};
            for (int i = 0; i < 4; ++i) {
                int n = 0;
                while (n < 9) {
                    const int tx = pl.x + kDx[i] * (n + 1);
                    const int ty = pl.y + kDy[i] * (n + 1);
                    const std::uint16_t b = block_at(m, grid, tx, ty);
                    if (b == 0x03FFu || !passable_block(b)) break;
                    if (solid_at(tx, ty)) break;
                    ++n;
                }
                *lens[i] = n;
            }
        }
        const int nx[4] = {pl.x, pl.x + 1, pl.x, pl.x - 1};
        const int ny[4] = {pl.y - 1, pl.y, pl.y + 1, pl.y};
        for (int i = 0; i < 4; ++i) {
            if (is_ledge(terrain_of_behavior(behavior_at(m, nx[i], ny[i]))))
                p.ledgeMask |= 1 << i;
        }
    }
    // An object event is not a map block: a statue, a person or a boulder stands
    // on a tile the grid calls walkable, and the step is refused anyway. Without
    // this a Mossdeep switch (which only slides statues) reads as nothing having
    // happened, and the read key promises a way the game will not take.
    const Objects objs = neighbour_objects(m, pl);
    p.objectMask = objs.mask;
    p.statueMask = objs.statue;
    p.boulderMask = objs.boulder;
    p.rockMask = objs.rock;
    p.treeMask = objs.tree;
    p.itemMask = objs.item;
    p.trainerMask = objs.trainer;
    if (objs.mask & 0x1) p.openN = false;
    if (objs.mask & 0x2) p.openE = false;
    if (objs.mask & 0x4) p.openS = false;
    if (objs.mask & 0x8) p.openW = false;

    // Sootopolis's ice counter, from the save block's var bank. The var is held
    // at 9/29/68 for the rest of the save once a staircase opens, so it only
    // means anything on the floor whose scripts own it.
    // struct Time at gLocalTime: days +0, hours +2, minutes +3. Only spoken if
    // it could be a real reading, so an uninitialised clock stays quiet.
    {
        const int hour = m.u8(addr::gLocalTime + 2);
        const int minute = m.u8(addr::gLocalTime + 3);
        if (hour < 24 && minute < 60) {
            p.clockHour = hour;
            p.clockMinute = minute;
        }
    }

    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (p.mapGroup == 15 && p.mapNum == 0 &&
        sb1 >= 0x02000000u && sb1 < 0x02040000u) {
                    const int steps = m.u16(sb1 + kVarIceStepCount);
            if (steps > 0 && steps < 1000) {
                p.iceSteps = steps;
                // 9/29/68 are 8/28/67 after the unlock script's own `addvar`.
                p.iceNext = steps < 9 ? 8 : (steps < 29 ? 28 : (steps < 68 ? 67 : 0));
            }
    }

    p.lastMoveTiles = g_t.last_move_tiles;
    p.openedBlocks = g_t.last_opened;
    p.closedBlocks = g_t.last_closed;
    p.changedBlocks = g_t.last_changed;
    p.totalChanges = g_t.total_changes;
    p.puzzleMap = g_t.puzzle_map;
    return true;
}

std::string puzzle_json(const PuzzleState& p) {
    char head[768];
    std::snprintf(head, sizeof(head),
                  "{\"ok\":%s,\"map\":[%d,%d],\"x\":%d,\"y\":%d,"
                  "\"underfoot\":\"%s\",\"facing\":\"%s\",\"triggers\":%d,"
                  "\"trigger_dist\":%d,\"trigger_dx\":%d,\"trigger_dy\":%d,"
                  "\"changed\":%d,\"opened\":%d,\"closed\":%d,\"changes\":%d,"
                  "\"last_move\":%d,\"puzzle_map\":%s,\"ice\":[%d,%d],"
                  "\"open\":{\"n\":%s,\"e\":%s,\"s\":%s,\"w\":%s},"
                  "\"grid\":[%d,%d,%lu],\"blocks\":[%lu,%lu,%lu,%lu]}",
                  p.ok ? "true" : "false", p.mapGroup, p.mapNum, p.x, p.y,
                  terrain_name(p.underfoot), terrain_name(p.facing),
                  p.coordEventCount, p.triggerDist, p.triggerDx, p.triggerDy,
                  p.changedBlocks, p.openedBlocks, p.closedBlocks, p.totalChanges,
                  p.lastMoveTiles, p.puzzleMap ? "true" : "false", p.iceSteps, p.iceNext,
                  p.openN ? "true" : "false", p.openE ? "true" : "false",
                  p.openS ? "true" : "false", p.openW ? "true" : "false",
                  p.gridWidth, p.gridHeight, static_cast<unsigned long>(p.gridBlocks),
                  static_cast<unsigned long>(p.blockN), static_cast<unsigned long>(p.blockE),
                  static_cast<unsigned long>(p.blockS), static_cast<unsigned long>(p.blockW));
    return head;
}

void puzzle_reset() { g_t = Tracker{}; }

namespace {
// Built below with the rest of the sentence helpers; declared here because the
// Trick House gate line is spoken straight out of puzzle_frame.
const char* count_word(int n);
void append_directions(std::string* out, const bool open[4]);

// Every other spoken line in this file starts with a capital; the Trick House
// colour names are lower case nouns, so their sentences need lifting.
void capitalise(std::string* s) {
    if (!s->empty() && (*s)[0] >= 'a' && (*s)[0] <= 'z') (*s)[0] = static_cast<char>((*s)[0] - 'a' + 'A');
}

// The sound a footstep makes on each surface. A cue, not a word: walking
// happens several times a second and speaking it would bury everything else,
// while a different timbre per surface is read without attention.
Cue step_cue_for(StepSurface s) {
    switch (s) {
        case StepSurface::Grass: return Cue::StepGrass;
        case StepSurface::Sand: return Cue::StepSand;
        case StepSurface::Water: return Cue::StepWater;
        case StepSurface::Ice: return Cue::StepIce;
        case StepSurface::Ash: return Cue::StepAsh;
        default: return Cue::Step;
    }
}
}  // namespace

void puzzle_frame(const emerald::touch::SceneState& scene, const Mem& m,
                  std::uint16_t host_keys) {
    ++g_t.frame;

    if (scene.kind != emerald::touch::SceneKind::Overworld || scene.menu.live ||
        scene.list.live) {
        g_t.have_pos = false;   // whatever we do next is a fresh start
        return;
    }
    if (m.u8(addr::sFieldMessageBoxMode) != 0) {
        g_t.have_pos = false;   // reading: the player is not walking
        return;
    }

    const Player p = read_player(m);
    if (!p.ok) return;

    // ── New map ──────────────────────────────────────────────────────────
    if (!g_t.have_map || p.mapGroup != g_t.mapGroup || p.mapNum != g_t.mapNum) {
        g_t.have_map = true;
        g_t.mapGroup = p.mapGroup;
        g_t.mapNum = p.mapNum;
        g_t.have_pos = false;
        reset_map_state();
        // Indoors, a coord-event tile is a floor mechanism (a gym plate, a
        // Trick House tile, a pit); outdoors it is a story trigger, and naming
        // those would be chatter. That is the game's own map type, never a map
        // id, so every indoor puzzle gets plate guidance from the first step
        // instead of only after a switch has already been found.
        Trigger probe[kCoordEventMax];
        g_t.indoor = m.u8(addr::gMapHeader + 0x17) == 8;   // MAP_TYPE_INDOOR
        g_t.puzzle_map = g_t.indoor && read_triggers(m, probe, kCoordEventMax) > 0;
    }

    // ── Terrain underfoot and in front ───────────────────────────────────
    // Only special ground is named. Normal floor, grass and cave rock are what
    // the player is already walking on and saying so on every step would make
    // the voice useless.
    const Terrain underfoot = terrain_of_behavior(behavior_at(m, p.x, p.y));
    if (underfoot != Terrain::Plain &&
        (static_cast<int>(underfoot) != g_t.announced_underfoot ||
         p.x != g_t.announced_underfoot_x || p.y != g_t.announced_underfoot_y)) {
        // Ice cracking underfoot: if the tile was Ice or ThinIce and is now
        // CrackedIce, the player gets no visual cue - announce the transition.
        const bool ice_cracked = (g_t.announced_underfoot == static_cast<int>(Terrain::Ice) ||
                                  g_t.announced_underfoot == static_cast<int>(Terrain::ThinIce)) &&
                                  underfoot == Terrain::CrackedIce &&
                                  p.x == g_t.announced_underfoot_x && p.y == g_t.announced_underfoot_y;
        g_t.announced_underfoot = static_cast<int>(underfoot);
        g_t.announced_underfoot_x = p.x;
        g_t.announced_underfoot_y = p.y;
        if (ice_cracked) {
            speak_now("The ice cracks!", false, true);
        } else if (const char* line = terrain_speech(underfoot); line && *line) {
            speak_now(line, false);
        }
    }
    // ── Footsteps ────────────────────────────────────────────────────────
    // Walking is the one thing a player does constantly and the game says
    // nothing about: a step is silent, so there is no way to count tiles, hear
    // a corridor end, or notice that the ground underfoot has changed. One
    // short sound per tile, coloured by surface, is what Pokemon Access gives a
    // GBA player here (its s_grass / s_sand / s_water / s_ice sets) and it is
    // the difference between walking and drifting.
    //
    // Only a change of tile counts: the game's sliding and forced moves are
    // announced as speech elsewhere, and a cue per frame while an ice slide runs
    // would machine-gun the other sounds.
    if (g_t.have_pos && (p.x != g_t.last_x || p.y != g_t.last_y)) {
        // A stair step is a ping, not the floor thud: that is how movement on
        // stairs stays countable, and the beacon keeps the same ping going
        // while the player is merely standing next to them. Forcing the beacon
        // restarts its interval, so this frame does not sound twice.
        if (tile_is_stairs(m, p.x, p.y)) {
            play_cue_beacon(Cue::StepStairs, true);
        } else {
            // gPlayerAvatar.flags bit 3 is surfing (the same byte read_puzzle
            // uses for the bike bits). The tile under a surfer is water
            // whatever the metatile says, and the step should sound like water.
            const bool surfing = (m.u8(addr::gPlayerAvatar) & 0x08) != 0;
            const int underfoot = behavior_at(m, p.x, p.y);
            const StepSurface surface =
                surfing ? StepSurface::Water : step_surface_of_behavior(underfoot);
            play_cue(step_cue_for(surface), nullptr);
            // Ground that answers back. A footstep says "you moved"; it cannot
            // say "this ice is already broken", "this ice is thin", or "there
            // is a waterfall here", and those are the tiles a player has to
            // decide about before taking the next step.
            const Terrain ground = terrain_of_behavior(underfoot);
            if (!surfing && ground == Terrain::CrackedIce) {
                play_cue(Cue::IceCrack, nullptr);
            } else if (!surfing && ground == Terrain::ThinIce) {
                play_cue(Cue::ThinIce, nullptr);
            } else if (ground == Terrain::Waterfall) {
                play_cue(Cue::Waterfall, nullptr);
            }
        }
    }

    int fx = 0, fy = 0;
    facing_step(p.facing, &fx, &fy);
    const Terrain facing = terrain_of_behavior(behavior_at(m, p.x + fx, p.y + fy));
    if (facing == Terrain::Waterfall) play_cue(Cue::Waterfall, nullptr);
    const bool facing_changed = facing != Terrain::Plain &&
        (static_cast<int>(facing) != g_t.announced_facing ||
         p.x + fx != g_t.announced_facing_x || p.y + fy != g_t.announced_facing_y);
    if (facing_changed) {
        g_t.announced_facing = static_cast<int>(facing);
        g_t.announced_facing_x = p.x + fx;
        g_t.announced_facing_y = p.y + fy;
        if (const char* line = terrain_speech(facing); line && *line)
            speak_now(line, false);
    }

    // ── Trick House 6: rotating gates ────────────────────────────────────
    // A gate is a sprite. Turning one rewrites nothing, so the room diff below
    // sees no change and the only thing a refused step says is "Blocked north."
    // — the same words a wall gets, for a gate that has just opened a way. The
    // engine keeps each orientation in the temp-var byte array, so a change in
    // that value IS the turn, and the arms it now has come from the game's own
    // arm table.
    if (p.mapGroup == 29 && p.mapNum == 8) {
        const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
        if (sb1 >= 0x02000000u && sb1 < 0x02040000u) {
            for (int i = 0; i < gate_count() && i < 16; ++i) {
                const int now = m.u8(sb1 + kVarVars + static_cast<std::uint32_t>(i));
                if (!g_t.have_gate) {
                    g_t.gate_orient[i] = now;
                    continue;
                }
                if (now == g_t.gate_orient[i]) continue;
                const int turn = ((now - g_t.gate_orient[i]) % 4 + 4) % 4;
                g_t.gate_orient[i] = now;
                if (turn != 1 && turn != 3) continue;   // not a quarter turn
                const Gate& gate = gates()[i];
                const int dx = gate.x - p.x, dy = gate.y - p.y;
                std::string line = "Gate";
                if (const char* words = count_word(std::abs(dx) + std::abs(dy))) {
                    line += ' ';
                    line += words;
                }
                line += ' ';
                line += compass(dx, dy);
                line += turn == 1 ? " turned clockwise. Arms now "
                                  : " turned anticlockwise. Arms now ";
                const int mask = gate_arms(gate.shape, now);
                bool arms[4];
                for (int d = 0; d < 4; ++d) arms[d] = ((mask >> d) & 1) != 0;
                append_directions(&line, arms);
                line += '.';
                speak_now(line.c_str(), false);
            }
            g_t.have_gate = true;
        }
    } else {
        g_t.have_gate = false;
    }

    // ── Trick House 7: arrow tiles and colour buttons ────────────────────
    // The arrows are objects sliding over coloured metatiles: the room does not
    // change when a button is pressed, so nothing else in this layer can say
    // what moved. The metatile gives the colour and the direction, and the
    // button tile gives the colour it works.
    if (p.mapGroup == 29 && p.mapNum == 9) {
        const ColourButton* under = button_at(p.x, p.y);
        ArrowTile arrow = arrow_tile(metatile_at(m, p.x + fx, p.y + fy));
        int tx = p.x + fx, ty = p.y + fy;
        // A button is drawn on an arrow tile, so the tile underfoot is only
        // worth naming when it is not the button being described below; naming
        // both made every press two sentences about the same square.
        if (!arrow.ok && !under) {
            arrow = arrow_tile(metatile_at(m, p.x, p.y));
            tx = p.x;
            ty = p.y;
        }
        if (arrow.ok && (g_t.arrow_x != tx || g_t.arrow_y != ty ||
                         g_t.arrow_colour != arrow.colour || g_t.arrow_dir != arrow.dir)) {
            g_t.arrow_x = tx;
            g_t.arrow_y = ty;
            g_t.arrow_colour = arrow.colour;
            g_t.arrow_dir = arrow.dir;
            std::string line = std::string(colour_name(arrow.colour)) +
                               " arrow, pointing " + arrow_dir_name(arrow.dir) + '.';
            capitalise(&line);
            speak_now(line.c_str(), false);
        }
        if (under) {
            if (g_t.button_x != p.x || g_t.button_y != p.y) {
                g_t.button_x = p.x;
                g_t.button_y = p.y;
                std::string line = std::string(colour_name(under->colour)) + " button. The " +
                                   colour_name(under->colour) +
                                   " arrows move one tile their way.";
                capitalise(&line);
                speak_now(line.c_str(), false);
            }
        } else {
            g_t.button_x = g_t.button_y = -999;
        }
    }

    // ── Statues, and Sootopolis's ice ────────────────────────────────────
    // A Mossdeep switch moves statue objects and rewrites no metatile, so the
    // room diff below cannot see it: the statues *are* the room. Their tiles are
    // hashed and a change is spoken, because a player who cannot see them move
    // has no way to know the switch did anything at all. The debounce keeps a
    // statue that walks over several frames to one sentence.
    {
        // The whole board, from the templates the puzzle itself moves. Reading
        // the spawned object events instead made this hash depend on the
        // camera: statues leaving the view left the set, so walking "moved"
        // statues that never moved, and a press in another room changed nothing
        // here. The template set is complete on every frame of the map.
        unsigned hash = 2166136261u;
        int sx[kTemplateCount];
        int sy[kTemplateCount];
        const int stones = puzzle_statues(m, sx, sy, kTemplateCount);
        for (int i = 0; i < stones; ++i)
            hash = (hash ^ static_cast<unsigned>(sx[i] * 131 + sy[i])) * 16777619u;
        if (stones > 0) {
            if (!g_t.have_stone) {
                g_t.have_stone = true;
                g_t.stone_hash = hash;
            } else if (hash != g_t.stone_hash) {
                g_t.stone_hash = hash;
                if (g_t.frame - g_t.stone_frame > 90) {
                    g_t.stone_frame = g_t.frame;
                    speak_now("Statues moved.", false, true);
                }
            }
        } else {
            g_t.have_stone = false;
        }
    }

    // ── Puzzle objects (turnstiles, barriers, etc.) ───────────────────────
    // Fortree Gym turnstiles, Mauville Gym barriers, and similar puzzle objects
    // are object events that move/rotate via scripts without metatile changes.
    // The room diff only sees metatile rewrites (setmetatile), so object motion
    // was invisible. Hash all non-player, non-statue objects on puzzle maps.
    if (g_t.puzzle_map) {
        unsigned hash = 2166136261u;
        for (int i = 0; i < kEventCount; ++i) {
            const std::uint32_t e = addr::gObjectEvents + static_cast<std::uint32_t>(i) * kEventSize;
            if ((m.u8(e) & 0x01) == 0) continue;       // inactive slot
            if ((m.u8(e + 1) & 0x60) != 0) continue;   // invisible / off-screen
            if ((m.u8(e + 2) & 0x01) != 0) continue;   // the player
            if (m.u8(e + kEventMapNum) != p.mapNum) continue;
            if (m.u8(e + kEventMapGroup) != p.mapGroup) continue;
            const int gfx = m.u8(e + kEventGraphics);
            if (gfx == kStatueGraphics) continue;      // already tracked above
            const int x = m.s16(e + kEventCoords) - kMapOffset;
            const int y = m.s16(e + kEventCoords + 2) - kMapOffset;
            hash = (hash ^ static_cast<unsigned>(x * 131 + y + gfx * 17)) * 16777619u;
        }
        if (!g_t.have_puzzle_objects) {
            g_t.have_puzzle_objects = true;
            g_t.puzzle_object_hash = hash;
        } else if (hash != g_t.puzzle_object_hash) {
            g_t.puzzle_object_hash = hash;
            if (g_t.frame - g_t.puzzle_object_frame > 90) {
                g_t.puzzle_object_frame = g_t.frame;
                speak_now("Objects moved.", false, true);
            }
        }
    } else {
        g_t.have_puzzle_objects = false;
    }

    // Sootopolis's staircase opens at 8, 28 and 67 ice steps, and the map script
    // adds one to the counter as it does, so the value crossing those ages is
    // the moment the floor changes under the player.
    {
        const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
        if (p.mapGroup == 15 && p.mapNum == 0 &&
            sb1 >= 0x02000000u && sb1 < 0x02040000u) {
            const int steps = m.u16(sb1 + kVarIceStepCount);
            if (steps > 0 && steps < 1000) {
                if (g_t.ice_steps < 0) {
                    g_t.ice_steps = steps;
                } else if (steps != g_t.ice_steps) {
                    // Crossing, not equality: the unlock script adds one to the
                    // var itself, so the read can see 8 or 9 for the same
                    // staircase depending on which frame it lands on.
                    const int before = g_t.ice_steps;
                    g_t.ice_steps = steps;
                    if (before < 8 && steps >= 8)
                        speak_now("First staircase open.", false, true);
                    else if (before < 28 && steps >= 28)
                        speak_now("Second staircase open.", false, true);
                    else if (before < 67 && steps >= 67)
                        speak_now("Third staircase open.", false, true);
                }
            }
        }
    }

    // ── Movement: did the player ask for it? ─────────────────────────────
    // A pad direction the host is holding, or a tap the layer queued, is a
    // player move. Anything else that changes the tile is the game moving the
    // player: an ice slide, a warp panel, a fall, a scripted push.
    // Two sources press directions: the host's own pad (active low) and the
    // synthesised pad the mod's action command drives (active high). A walk the
    // harness asks for arrives through the second one, so a refused step would
    // go unseen while only the host keys were consulted.
    const std::uint16_t pressed_directions = static_cast<std::uint16_t>(
        ((~host_keys) & 0x00F0u) |
        (emerald::touch::core().synth.last_pressed() & 0x00F0u));
    const bool direction_held = pressed_directions != 0;
    const bool input_idle = emerald::touch::core().synth.idle();
    const int dx = p.x - g_t.last_x;
    const int dy = p.y - g_t.last_y;
    const bool moved = g_t.have_pos && (dx != 0 || dy != 0);

    // ── Refused step ─────────────────────────────────────────────────────
    // Press a direction against a wall, a closed energy beam or a fence and
    // nothing at all happens: no sound, no hint, no change on screen a player
    // without sight can use. That makes a switchable maze impossible to probe
    // by ear, so a direction held for several frames against an impassable
    // tile is spoken once per tile, direction and blocking block. The block
    // value is part of the key because a beam that flips is a different
    // metatile, so a plate press that changes what blocks a step is heard
    // again rather than staying silent.
    int want_x = 0, want_y = 0;
    if (pressed_directions & 0x0010u) want_x = 1;         // KEY_RIGHT
    else if (pressed_directions & 0x0020u) want_x = -1;   // KEY_LEFT
    else if (pressed_directions & 0x0040u) want_y = -1;   // KEY_UP
    else if (pressed_directions & 0x0080u) want_y = 1;    // KEY_DOWN
    if ((want_x || want_y) && g_t.have_pos) {
        if (!g_t.press_active) {         // a new press starts
            g_t.press_active = true;
            g_t.press_x = want_x;
            g_t.press_y = want_y;
            g_t.press_moved = false;
        }
        if (moved) g_t.press_moved = true;
    } else if (g_t.press_active) {       // the press ended: did it move us?
        g_t.press_active = false;
        if (!g_t.press_moved) {
            const Grid g = grid_of(m);
            if (g.ok) {
                const std::uint16_t block = block_at(m, g, p.x + g_t.press_x, p.y + g_t.press_y);
                const bool changed_block = block != g_t.block_value || p.x != g_t.block_x ||
                                           p.y != g_t.block_y ||
                                           g_t.press_x != g_t.block_dx ||
                                           g_t.press_y != g_t.block_dy;
                // A ledge is not a wall: it is the door you jump. Naming it
                // twice (once as terrain, once as "Blocked") would bury the
                // one useful word in a contradiction.
                const Terrain into = terrain_of_behavior(
                    behavior_at(m, p.x + g_t.press_x, p.y + g_t.press_y));
                if (!passable_block(block) && changed_block && !is_ledge(into)) {
                    g_t.block_value = block;
                    g_t.block_x = p.x;
                    g_t.block_y = p.y;
                    g_t.block_dx = g_t.press_x;
                    g_t.block_dy = g_t.press_y;
                    const std::string line =
                        "Blocked " + std::string(compass(g_t.press_x, g_t.press_y)) + ".";
                    // A refused step is silence, which is why a wall has to be
                    // looked for. The bump is the sound of finding it: short,
                    // dull and unlike a footstep, so the edge of the room is
                    // felt on the way in rather than only spoken once.
                    // The refused step has a side, so the bump does too: a
                    // wall to the west is heard on the left.
                    const int pan = g_t.press_x > 0 ? 650 : (g_t.press_x < 0 ? -650 : 0);
                    play_cue(Cue::Wall, nullptr, pan);
                    speak_now(line.c_str(), false);
                }
            }
        }
    }

    if (moved && !direction_held && input_idle) {
        g_t.forced_tiles += std::abs(dx) + std::abs(dy);
        g_t.forced_dx += dx;
        g_t.forced_dy += dy;
        g_t.forced_idle = 0;
    } else if (!moved) {
        ++g_t.forced_idle;
        if (g_t.forced_tiles >= 2 && g_t.forced_idle >= 4) {
            const std::string where = compass(g_t.forced_dx, g_t.forced_dy);
            const std::string line = "You were moved " + std::to_string(g_t.forced_tiles) +
                                     " tiles " + where + ".";
            g_t.last_move_tiles = g_t.forced_tiles;
            g_t.forced_tiles = 0;
            g_t.forced_dx = g_t.forced_dy = 0;
            speak_now(line.c_str(), false);
        }
    } else {
        // A player-driven step: the previous forced move (if any) is over.
        g_t.forced_tiles = 0;
        g_t.forced_dx = g_t.forced_dy = 0;
        g_t.forced_idle = 0;
    }
    g_t.last_x = p.x;
    g_t.last_y = p.y;
    g_t.have_pos = true;
    g_t.still = moved ? 0 : g_t.still + 1;

    // ── Room geometry ────────────────────────────────────────────────────
    // Keep a baseline of the window and diff against it. A map script
    // rewriting the room (a switch, a turnstile, a statue, a door opening)
    // shows up as a diff, and the direction of the change is what a sighted
    // player sees happening.
    //
    // The baseline is indexed by world tile, not by offset from the player.
    // That matters twice over. A one-tile step shifts every offset, so an
    // offset diff would report the whole window as changed on every step. And
    // a pressure plate's script rewrites the beams on the very frame the
    // player lands on it, so a baseline taken after arrival already contains
    // the new room: the plates in Mauville Gym fired all through the run and
    // yet nothing was ever spoken. Comparing world tiles on arrival catches
    // that frame, and the baseline is then retaken for the tile we now stand on.
    auto diff_room = [&]() {
        const Grid g = grid_of(m);
        if (!g.ok || !g_t.have_snapshot) return;
        if (g_t.snapshot.size() != static_cast<std::size_t>((2 * kScanRadius + 1) *
                                                          (2 * kScanRadius + 1)))
            return;
        int changed = 0, opened = 0, closed = 0;
        long sum_dx = 0, sum_dy = 0;
        std::size_t i = 0;
        for (int sy = -kScanRadius; sy <= kScanRadius; ++sy) {
            for (int sx = -kScanRadius; sx <= kScanRadius; ++sx, ++i) {
                const int wx = g_t.snap_x + sx, wy = g_t.snap_y + sy;
                const std::uint16_t now = block_at(m, g, wx, wy);
                if (now == g_t.snapshot[i]) continue;
                const bool was_open = passable_block(g_t.snapshot[i]);
                const bool is_open = passable_block(now);
                if (was_open == is_open && (now & 0x03FF) == (g_t.snapshot[i] & 0x03FF))
                    continue;   // elevation-only change: not a path
                ++changed;
                // The tile underfoot is where the press happened: a plate
                // rewrites its own metatile when it fires. Count that as the
                // press, never as a path, or a plate that is solid until
                // pressed would supply the one "opening" that turns every
                // ordinary press into a swap.
                if (wx != p.x || wy != p.y) {
                    if (!was_open && is_open) ++opened;
                    if (was_open && !is_open) ++closed;
                }
                sum_dx += wx - p.x;
                sum_dy += wy - p.y;
                g_t.snapshot[i] = now;
            }
        }
        g_t.last_changed = changed;
        g_t.last_opened = opened;
        g_t.last_closed = closed;
        if (changed == 0) return;
        // Narration is for a room whose floor IS a mechanism. A metatile change
        // alone is not proof of one: the truck's door closes itself the moment
        // the ride ends, and that rewrite was spoken as "The room changed
        // east." on a map with no puzzle anywhere in it.
        if (!g_t.puzzle_map) return;
        const std::string where = compass(
            std::abs(sum_dx) < 2 ? 0 : (sum_dx > 0 ? 1 : -1),
            std::abs(sum_dy) < 2 ? 0 : (sum_dy > 0 ? 1 : -1));
        ++g_t.total_changes;
        // Say which way, not just that something happened: a switch that
        // raises beams without changing passability is still a change the
        // player has to connect to the plate they stepped on.
        if (opened > 0 && closed == 0) {
            speak_now(("A path opened " + where + ".").c_str(), false);
        } else if (closed > 0 && opened == 0) {
            speak_now(("A path closed " + where + ".").c_str(), false);
        } else if (opened > 0 && closed > 0) {
            // Paths that were open closed while others opened: the room
            // swapped one arrangement for another. "The room changed" hid
            // that, so a player who stepped off a plate to find their route
            // barred had no way to tell it was the press that did it - which
            // is exactly what Mauville Gym's beam switches do on every press.
            speak_now(("Paths swapped " + where + ".").c_str(), false);
        } else {
            speak_now(("The room changed " + where + ".").c_str(), false);
        }
        // A press can seal the tile the player is standing on (Mauville's beams
        // do). The line above says which way the paths moved, not that the room
        // you are in just closed behind you.
        {
            static const int kDx[4] = {0, 1, 0, -1};
            static const int kDy[4] = {-1, 0, 1, 0};
            bool way = false;
            for (int k = 0; k < 4 && !way; ++k) {
                const std::uint16_t b =
                    block_at(m, g, p.x + kDx[k], p.y + kDy[k]);
                way = b != 0x03FFu && passable_block(b);
            }
            if (!way) speak_now("You are walled in.", false);
        }
    };

    const bool tile_changed =
        !g_t.have_snapshot || p.x != g_t.snap_x || p.y != g_t.snap_y;
    if (tile_changed) {
        diff_room();            // did the step itself rewrite the room?
        snapshot_window(m, p);  // new baseline, taken after the script ran
    } else if (g_t.still >= 1) {
        diff_room();            // a script that wrote a frame or two later
    }

    // ── Trigger tiles, once the map has shown it has a puzzle ────────────
    // Both halves of the gate matter. puzzle_map is set by a room diff, a ledge
    // or a pit, and only the first of those means "this room is a mechanism";
    // an outdoor route has ledges (Route 103, 104, 110, 111, 119...) and story
    // triggers on its coord-event list, so a ledge alone used to turn the
    // route's cutscene tile into "Step plate two steps north." — the outdoor
    // chatter this gate exists to prevent. The map type is the game's own
    // answer, so it is checked again here rather than trusted transitively.
    if (g_t.puzzle_map && g_t.indoor && g_t.still >= kSettleFrames) {
        Trigger triggers[kCoordEventMax];
        const int count = read_triggers(m, triggers, kCoordEventMax);
        int best = 1 << 30, bx = 0, by = 0;
        for (int i = 0; i < count; ++i) {
            if (triggers[i].elevation != 0 && triggers[i].elevation != 3 &&
                triggers[i].elevation != p.elevation)
                continue;
            const int ddx = triggers[i].x - p.x;
            const int ddy = triggers[i].y - p.y;
            const int d = std::abs(ddx) + std::abs(ddy);
            if (d == 0) { best = 0; bx = ddx; by = ddy; break; }   // standing on it
            if (d < best) { best = d; bx = ddx; by = ddy; }
        }
        if (best > 0 && best <= 2 &&
            (g_t.trigger_notice_x != p.x + bx || g_t.trigger_notice_y != p.y + by)) {
            g_t.trigger_notice_x = p.x + bx;
            g_t.trigger_notice_y = p.y + by;
            const std::string steps =
                best == 1 ? "one step " : "two steps ";
            speak_now(("Step plate " + std::string(steps) + compass(bx, by) + ".").c_str(),
                      false);
        }
        if (best == 0) {
            // Standing on one: it fires by itself, so the room's answer is the
            // news. But a plate already pressed does nothing at all, and
            // silence on a plate tile is indistinguishable from silence on
            // plain floor - the player then presses it again believing the
            // first press was missed. Say once per tile that a plate is here.
            if (g_t.underfoot_notice_x != p.x || g_t.underfoot_notice_y != p.y) {
                g_t.underfoot_notice_x = p.x;
                g_t.underfoot_notice_y = p.y;
                // The plate just answered: a switch click says so before the
                // words, and does it while the player is still looking at the
                // board rather than after a spoken sentence has finished.
                play_cue(Cue::Switch, nullptr);
                speak_now("Plate underfoot.", false);
            }
            // Forgetting the notice lets the next approach speak.
            g_t.trigger_notice_x = g_t.trigger_notice_y = -999;
        }
        // Keep the reading for the read key, whether or not it was announced.
        g_t.trigger_dist = best == (1 << 30) ? -1 : best;
        g_t.trigger_dx = best > 0 ? bx : 0;
        g_t.trigger_dy = best > 0 ? by : 0;
        g_t.trigger_on = best == 0;
        if (best >= 0 && best < (1 << 30)) {
            const Grid g = grid_of(m);
            g_t.trigger_raised = !passable_block(block_at(m, g, p.x + bx, p.y + by));
        }
    }

    // ── Ledges ───────────────────────────────────────────────────────────
    // A ledge is the one blocked tile that is a door, and the jump happens in
    // a single press, so there is no frame where turning towards it can speak:
    // walking straight into one produced no cue at all on the first re-walk.
    // It is announced by distance and compass point like the pits, before the
    // step, and the sentence carries the way you jump - a ledge only jumps one
    // way, and standing on the landing side makes it a wall again.
    //
    // No settle gate here, unlike the pits: a pit is stepped onto and you stay
    // standing, but a ledge is crossed *by* the press, so waiting for the player
    // to stand still means the cue arrives after the jump - or never at all on a
    // continuous walk. Two tiles is the whole approach.
    {
        int best = 1 << 30, bx = 0, by = 0, jump_x = 0, jump_y = 0;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int d = std::abs(dx) + std::abs(dy);
                if (d < 1 || d > 2) continue;
                const Terrain t =
                    terrain_of_behavior(behavior_at(m, p.x + dx, p.y + dy));
                if (!is_ledge(t)) continue;
                int jx = 0, jy = 0;
                ledge_jump(t, &jx, &jy);
                if (d < best) {
                    best = d;
                    bx = dx;
                    by = dy;
                    jump_x = jx;
                    jump_y = jy;
                }
            }
        }
        if (best >= (1 << 30)) {
            // Out of range: forget the last one, so walking away and coming back
            // to the same ledge speaks again. Without this the cue was said once
            // per ledge for the whole session.
            g_t.ledge_x = g_t.ledge_y = -999;
        }
        if (best < (1 << 30)) {
            // The jump vector is the way the player travels, so it points from
            // the standing side to the landing side: same direction as the
            // ledge seen from here. Opposite means a wall until you walk round.
            const bool crossable = (bx * jump_x + by * jump_y) > 0;
            // The approach cue is the one that has to beat the press, so it is
            // not gated. The far-side cue can wait for the player to stand:
            // otherwise the jump animation's own frames - where the player is
            // momentarily over the ledge tile - announce a cut-off route that
            // is not there.
            const bool ready = crossable || g_t.still >= kSettleFrames;
            // "Fresh" is the ledge tile, not the sentence: the same words for a
            // different ledge are a different fact, and the speaker drops an
            // identical line repeated inside 90 frames. The line therefore
            // carries the ledge's own distance and bearing, and this key is what
            // keeps two different doors from collapsing into one announcement.
            const bool fresh = g_t.ledge_x != p.x + bx || g_t.ledge_y != p.y + by;
            if (ready && fresh) {
                // A map whose only affordance is ledges (Flannery's room) also
                // has no coord events, so the read key needs telling here too.
                // Outdoors a ledge is just a ledge: the map stays a route.
                if (g_t.indoor) g_t.puzzle_map = true;
                g_t.ledge_x = p.x + bx;
                g_t.ledge_y = p.y + by;
                const std::string line =
                    std::string("Ledge ") + (best == 1 ? "one step " : "two steps ") +
                    compass(bx, by) + ". " +
                    (crossable ? std::string("Jump ") + compass(jump_x, jump_y) +
                                     " to cross it."
                               : std::string("It only jumps ") + compass(jump_x, jump_y) +
                                     ". You are on the far side.");
                // Every approach, not every first approach: the same words for
                // the same ledge after walking away and back are news again.
                speak_now(line.c_str(), false, true);
            }
        }
    }

    // ── Pits and vents ───────────────────────────────────────────────────
    // Lavaridge Gym is two floors built out of nothing but these tiles: one
    // drops you into the basement, one throws you back up. Learning that by
    // landing in it is not playable, so they are named the way the plates are
    // - by distance and compass point - before the step is taken.
    if (g_t.still >= kSettleFrames) {
        int best = 1 << 30, bx = 0, by = 0, kind = 0;   // 1 = pit, 2 = vent
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int d = std::abs(dx) + std::abs(dy);
                if (d > 2) continue;
                const Terrain t =
                    terrain_of_behavior(behavior_at(m, p.x + dx, p.y + dy));
                const int k = t == Terrain::Pit ? 1
                              : t == Terrain::Vent ? 2
                              : t == Terrain::Hole ? 3
                                                   : 0;
                if (k == 0) continue;
                if (d < best) { best = d; bx = dx; by = dy; kind = k; }
            }
        }
        if (kind == 0) {
            // Out of range: re-arm. Without this the same pit was announced once
            // per session, and the second fall into it was silent.
            g_t.hazard_x = g_t.hazard_y = -999;
        }
        if (kind > 0) {
            // These maps are puzzles with no coord events and no room diff, so
            // the read key needs telling; finding one is proof enough. Pits are
            // gym floors and dungeon holes, never a route feature, but the gate
            // is the same map type as everywhere else: one rule, one place.
            if (g_t.indoor) g_t.puzzle_map = true;
            if (best == 0) {
                if (g_t.underfoot_notice_x != p.x || g_t.underfoot_notice_y != p.y) {
                    g_t.underfoot_notice_x = p.x;
                    g_t.underfoot_notice_y = p.y;
                    // allow_repeat: falling into the same pit twice is two
                    // events, and the second must not be swallowed because the
                    // first said the same words.
                    // A pit or a hole is the one square where the next step is
                    // a fall: the sound is the floor giving way under the words.
                    if (kind == 1 || kind == 3) play_cue(Cue::Fall, nullptr);
                    speak_now(kind == 1 ? "Pit underfoot."
                              : kind == 3 ? "Hole underfoot. You will fall through."
                                          : "Vent underfoot.",
                              false, true);
                }
            } else if (g_t.hazard_x != p.x + bx || g_t.hazard_y != p.y + by) {
                g_t.hazard_x = p.x + bx;
                g_t.hazard_y = p.y + by;
                speak_now((std::string(kind == 1 ? "Pit "
                                        : kind == 3   ? "Hole "
                                                      : "Vent ") +
                           (best == 1 ? "one step " : "two steps ") +
                           compass(bx, by) + ".").c_str(), false, true);
            }
        }
    }
}

// ── Read-key sentence ────────────────────────────────────────────────────
namespace {

const char* count_word(int n) {
    switch (n) {
        case 1: return "one step";
        case 2: return "two steps";
        case 3: return "three steps";
        case 4: return "four steps";
        case 5: return "five steps";
        case 6: return "six steps";
        case 7: return "seven steps";
        case 8: return "eight steps";
        case 9: return "nine steps";
        default: return nullptr;
    }
}

// "north", "north and east", "north, east and south"
void append_directions(std::string* out, const bool open[4]) {
    static const char* const names[4] = {"north", "east", "south", "west"};
    int listed = 0, total = 0;
    for (int i = 0; i < 4; ++i) total += open[i] ? 1 : 0;
    if (total == 0) return;
    for (int i = 0; i < 4; ++i) {
        if (!open[i]) continue;
        if (listed > 0) *out += (listed == total - 1) ? " and " : ", ";
        *out += names[i];
        ++listed;
    }
}

}  // namespace

std::string puzzle_context_speech(const PuzzleState& p) {
    // Ice is its own paragraph: the step counter matters on a map whose room
    // has not changed yet, which is exactly when `puzzleMap` is still false.
    //
    // `puzzleMap` alone is not enough to call a room a puzzle: Mossdeep's
    // switches slide statue *objects* and rewrite no metatile, so the diff never
    // fires there and the statues read as ordinary walls - silence on the one
    // map whose whole maze is those statues. A map with coord-event triggers is
    // a puzzle even before its floor changes.
    if (!p.ok) return std::string();
    // A cracked floor or a bike rail is a floor the ride decides: Sky Pillar
    // has no trigger, no ice counter and no geometry change until a tile
    // breaks, so the speed fact is what makes that room readable at all.
    // The Trick House is eight separate puzzles behind one door, each with its
    // own state variable; the corridor and the door speak for themselves, but
    // inside a puzzle the only fact worth having is which one you are in and
    // whether it has been touched.
    // A coord-event tile is a floor mechanism only indoors; outdoors it is the
    // script that plays a scene when you walk over it. `puzzle_frame` already
    // asks MAP_TYPE_INDOOR for exactly this reason, so the read key uses the
    // same fact instead of calling every route trigger a plate: before this,
    // every route, town and cutscene tile read "Puzzle. Plate five steps north."
    const bool plates = p.indoor && p.coordEventCount > 0;
    const bool trick_house = p.mapGroup == 29 && p.mapNum >= 3 && p.mapNum <= 10;
    const bool speed_matters =
        p.underfoot == Terrain::CrackedFloor || p.facing == Terrain::CrackedFloor ||
        p.underfoot == Terrain::Rail || p.facing == Terrain::Rail ||
        p.underfoot == Terrain::MuddySlope || p.facing == Terrain::MuddySlope ||
        p.underfoot == Terrain::BumpySlope || p.facing == Terrain::BumpySlope;
    // Water is the other terrain that answers a question the player is asking
    // ("can I cross?"), so it earns a line of its own rather than silence.
    const bool hm_route =
        p.underfoot == Terrain::DeepWater || p.facing == Terrain::DeepWater ||
        p.underfoot == Terrain::Waterfall || p.facing == Terrain::Waterfall;
    const bool puzzle_here = p.puzzleMap || p.iceSteps > 0 ||
                             plates || speed_matters ||
                             trick_house || hm_route;
    if (!puzzle_here) return std::string();
    std::string out;
    if (p.iceSteps > 0) {
        out = "Ice. ";
        out += std::to_string(p.iceSteps);
        out += p.iceSteps == 1 ? " step" : " steps";
        if (p.iceNext > 0) {
            out += ", next staircase at ";
            out += std::to_string(p.iceNext);
        }
        out += '.';
    } else if (trick_house) {
        out = "Trick House, puzzle ";
        out += std::to_string(p.mapNum - 2);
        out += '.';
    } else if (hm_route) {
        out = (p.underfoot == Terrain::Waterfall || p.facing == Terrain::Waterfall)
                  ? "Waterfall."
                  : "Deep water.";
    } else if (!p.puzzleMap && !plates) {
        // Terrain-only: a cracked floor or a rail, with no switchboard under it.
        out = "Floor.";
    } else {
        out = "Puzzle.";
    }
    if (plates && p.onTrigger) {
        out += " Plate underfoot.";
    } else if (plates && p.triggerDist > 0 && p.triggerDist <= 9) {
        const char* words = count_word(p.triggerDist);
        if (words) {
            out += " Plate ";
            out += words;
            out += ' ';
            out += compass(p.triggerDx, p.triggerDy);
            out += p.triggerRaised ? ", raised." : ".";
        }
    }
    // Trick House 6: a gate's arms are not written on the floor, so the gate
    // itself has to be named with the way it points right now. Without this the
    // read key says "Blocked north." for a gate that is the door.
    if (p.gateMask) {
        static const char* kSide[4] = {"north", "east", "south", "west"};
        for (int d = 0; d < 4; ++d) {
            if (!(p.gateMask & (1 << d))) continue;
            out += " Gate ";
            out += kSide[d];
            out += ": arms ";
            bool arms[4];
            for (int i = 0; i < 4; ++i) arms[i] = ((p.gateArms[d] >> i) & 1) != 0;
            append_directions(&out, arms);
            out += '.';
        }
    }

    // Ways out of the tile underfoot. Blocked is the fact a wall and a beam
    // share, so this reads the same in every gym.
    bool open[4] = {p.openN, p.openE, p.openS, p.openW};
    bool ledge[4];
    for (int i = 0; i < 4; ++i) ledge[i] = ((p.ledgeMask >> i) & 1) != 0;
    // A ledge is blocked to walk into but is not a wall: it is reported on its
    // own line so "Blocked south." never stands where the only door is.
    // A statue or a person is not a wall: it is a thing that may move, so it is
    // named on its own line instead of being folded into "Blocked" - which is
    // the whole difference between a Mossdeep statue maze and a solid room.
    bool statue[4], person[4];
    for (int i = 0; i < 4; ++i) {
        statue[i] = ((p.statueMask >> i) & 1) != 0;
        const int unnamed = p.objectMask & ~(p.statueMask | p.boulderMask |
                                            p.rockMask | p.treeMask |
                                            p.itemMask | p.trainerMask);
        person[i] = ((unnamed >> i) & 1) != 0;
    }
    bool blocked[4] = {!p.openN && !ledge[0] && !statue[0] && !person[0],
                       !p.openE && !ledge[1] && !statue[1] && !person[1],
                       !p.openS && !ledge[2] && !statue[2] && !person[2],
                       !p.openW && !ledge[3] && !statue[3] && !person[3]};
    int open_count = 0;
    for (int i = 0; i < 4; ++i) open_count += open[i] ? 1 : 0;
    if (open_count == 0) {
        out += " Boxed in.";
    } else if (open_count < 4) {
        out += " Open ";
        append_directions(&out, open);
        out += '.';
        // Only name the blocked ways when there are few enough to be useful.
        int blocked_count = 4 - open_count;
        if (blocked_count <= 2) {
            bool walls[4];
            int wall_count = 0;
            for (int i = 0; i < 4; ++i) {
                walls[i] = blocked[i];
                wall_count += walls[i] ? 1 : 0;
            }
            if (wall_count > 0) {
                out += " Blocked ";
                append_directions(&out, walls);
                out += '.';
            }
        }
    }
    // The room's shape, in tiles, for the ways that are more than a step long.
    {
        const int lens[4] = {p.freeN, p.freeE, p.freeS, p.freeW};
        static const char* const kDirName[4] = {"north", "east", "south", "west"};
        std::string runs;
        for (int i = 0; i < 4; ++i) {
            if (lens[i] < 2) continue;      // one tile is already "Open north"
            if (!runs.empty()) runs += ", ";
            runs += kDirName[i];
            runs += ' ';
            runs += std::to_string(lens[i]);
        }
        if (!runs.empty()) out += " Corridor " + runs + ".";
    }
    int ledge_count = 0;
    for (int i = 0; i < 4; ++i) ledge_count += ledge[i] ? 1 : 0;
    if (ledge_count > 0) {
        out += " Ledge ";
        append_directions(&out, ledge);
        out += '.';
    }
    // Name each kind of object by what it is, in the order a player would try
    // them: a statue and a boulder are puzzles, a rock and a tree are HMs, an
    // item is a pickup, a trainer is a fight, and only then a person.
    auto say_kind = [&out](const char* name, int mask) {
        if (!mask) return;
        bool dirs[4];
        for (int i = 0; i < 4; ++i) dirs[i] = ((mask >> i) & 1) != 0;
        out += ' ';
        out += name;
        out += ' ';
        append_directions(&out, dirs);
        out += '.';
    };
    if (p.statueMask) {
        out += " Statue ";
        append_directions(&out, statue);
        out += '.';
    }
    say_kind("Boulder", p.boulderMask);
    say_kind("Cracked rock", p.rockMask);
    say_kind("Cuttable tree", p.treeMask);
    say_kind("Item", p.itemMask);
    say_kind("Trainer", p.trainerMask);
    if ((p.objectMask & ~(p.statueMask | p.boulderMask | p.rockMask |
                          p.treeMask | p.itemMask | p.trainerMask)) != 0) {
        out += " Person ";
        append_directions(&out, person);
        out += '.';
    }
    // Whether the route is actually usable. Naming the terrain and leaving the
    // HM as an exercise is the same half-answer the boulder used to give: a
    // player who cannot see the water cannot tell whether the badge is enough.
    {
        const Terrain hm_terrain =
            p.facing != Terrain::Plain ? p.facing : p.underfoot;
        if (hm_terrain == Terrain::DeepWater) {
            if (!p.hasSurf)
                out += " You need Surf.";
            else if (!p.hasSurfBadge)
                out += " You need the Balance Badge.";
            else
                out += " You have Surf.";
        } else if (hm_terrain == Terrain::Waterfall) {
            if (!p.hasWaterfall)
                out += " You need Waterfall.";
            else if (!p.hasWaterfallBadge)
                out += " You need the Rain Badge.";
            else
                out += " You have Waterfall.";
        }
    }
    // How the player is moving, when the floor cares. Sky Pillar's cracked
    // tiles break under a slow step and its rails answer only the Mach Bike, so
    // naming the floor without naming the ride is half the fact.
    if (trick_house) {
        // VAR_TRICK_HOUSE_PUZZLE_1_STATE .. 8_STATE are consecutive.
        out += (p.trickState == 0 ? " Untouched." : " In progress.");
    }
    // Time of day decides a few gates and encounters, and the screen showed a
    // clock face a blind player could not read. Only on the read key.
    if (p.clockHour >= 0) {
        char clock[32];
        std::snprintf(clock, sizeof clock, " Clock %d:%02d.", p.clockHour, p.clockMinute);
        out += clock;
    }
    if (speed_matters) {
        switch (p.bike) {
            case 1: out += " Riding the Mach Bike."; break;
            case 2: out += " Riding the Acro Bike."; break;
            case 3: out += " Surfing."; break;
            case 4: out += " Diving."; break;
            default: out += " On foot."; break;
        }
    }
    return out;
}

int metatile_behavior_at(const Mem& m, int x, int y) {
    return behavior_at(m, x, y);
}

}  // namespace emerald::accessibility
