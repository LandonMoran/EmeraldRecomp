// emerald_nav.cpp — where the exits are, and what the player is walking up to.
//
// Facts come from the pinned pokemerald revision (see emerald_guest.h):
//   gMapHeader            MapHeader   @0x02037318
//     +0x04               const struct MapEvents *events        (ROM pointer)
// struct MapEvents      objectEventCount u8 @0, warpCount u8 @1,
//                         objectEvents * @4, warps * @8,
//                         coordEventCount u8 @2, bgEventCount u8 @3,
//                         bgEvents * @0x10
//   struct WarpEvent      s16 x, s16 y, u8 elevation, u8 warpId, u8 mapNum,
//                         u8 mapGroup                        (8 bytes)
//   struct BgEvent        u16 x @0, u16 y @2, u8 elevation @4, u8 kind @5,
//                         const u8 *script @8                 (12 bytes)
//                         BG_EVENT_PLAYER_FACING_* (constants/event_bg.h):
//                         0 any, 1 north, 2 south, 3 east, 4 west,
//                         7 hidden item, 8 secret base
//   The engine's own GetBackgroundEventAtPosition walks that 12-byte table,
//   matching x, y and (record elevation == 0 or == the player's); its caller
//   GetInteractedBackgroundEventScript then gates on kind, so a sign is only
//   readable from the side it was authored for. Both are mirrored here.
//   struct ObjectEvent    active:1 @0, invisible:1 @1.5, isPlayer:1 @2,
//                         graphicsId @0x05, trainerType @0x07,
//                         mapNum @0x09, mapGroup @0x0A,
//                         currentElevation:4 @0x0B, coords @0x10
// Object graphics id 59 (OBJ_EVENT_GFX_ITEM_BALL) is an item ball on the field.

#include "emerald_nav.h"

#include "emerald_puzzle.h"   // map_tile_open / map_tile_hole / bag_has_tmhm

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "emerald_a11y.h"      // speak_now (used indirectly through cues)
#include "emerald_cues.h"
#include "emerald_map_names.h"
#include "emerald_sprites.h"
#include "touch/emerald_scene.h"   // SceneKind / SceneState

namespace emerald::accessibility {
namespace {
// Stereo position for something at horizontal offset dx: a door, person or
// sign to the east is heard on the right, to the west on the left, and
// anything directly ahead or behind stays centred (two speakers cannot say
// "in front", and a wrong side is worse than no side). 650 rather than 1000
// keeps the near channel audible alongside the speech that rides with it.
int pan_for(int dx) {
    if (dx > 0) return 650;
    if (dx < 0) return -650;
    return 0;
}
}  // namespace
}  // namespace emerald::accessibility

namespace emerald::accessibility {
namespace {

namespace addr = emerald::guest::addr;
using emerald::guest::Mem;

constexpr std::uint32_t kMapEventsPtr = 0x04;
constexpr std::uint32_t kMapEventsWarpCount = 0x01;
constexpr std::uint32_t kMapEventsBgCount = 0x03;
constexpr std::uint32_t kMapEventsWarps = 0x08;
constexpr std::uint32_t kMapEventsBgEvents = 0x10;
constexpr std::uint32_t kWarpEventSize = 8;

// MapHeader: mapLayout @0x00, events @0x04, mapScripts @0x08,
//            connections @0x0C (global.fieldmap.h). +0x08 is a *script*
//            pointer, and reading it as the table silently produced no roads.
//   struct MapConnections { s32 count; const MapConnection *connections; }
//   struct MapConnection  { u8 direction; s32 offset; u8 mapGroup; u8 mapNum; }
//   - direction at +0, mapGroup at +8, mapNum at +9, 12 bytes with padding.
// Direction codes are the engine's: 1 north, 2 south, 3 west, 4 east.
constexpr std::uint32_t kMapLayoutPtr = 0x00;
constexpr std::uint32_t kMapConnectionsPtr = 0x0C;
constexpr std::uint32_t kMapConnectionSize = 12;
constexpr int kConnNorth = 1, kConnSouth = 2, kConnWest = 3, kConnEast = 4;
constexpr int kConnNoticeTiles = 3;

// Background events: signs, the wall clock, the TV, shelves. They have no
// sprite, so nothing in the object list can say where they are.
constexpr std::uint32_t kBgEventSize = 12;
constexpr std::uint32_t kBgEventX = 0x00;
constexpr std::uint32_t kBgEventY = 0x02;
constexpr std::uint32_t kBgEventElevation = 0x04;
constexpr std::uint32_t kBgEventKind = 0x05;
constexpr std::uint32_t kBgEventScript = 0x08;
constexpr int kBgEventCountMax = 32;     // generous: real maps carry 0..12

// BG_EVENT_PLAYER_FACING_* — which way the player must face to read one.
constexpr int kBgFacingAny = 0;
constexpr int kBgFacingNorth = 1;
constexpr int kBgFacingSouth = 2;
constexpr int kBgFacingEast = 3;
constexpr int kBgFacingWest = 4;

constexpr std::uint32_t kEventSize = 0x24;
constexpr std::uint32_t kEventCoords = 0x10;
constexpr std::uint32_t kEventGraphics = 0x05;
constexpr std::uint32_t kEventTrainerType = 0x07;
constexpr std::uint32_t kEventMapNum = 0x09;
constexpr std::uint32_t kEventMapGroup = 0x0A;
constexpr std::uint32_t kEventElevation = 0x0B;
constexpr int kEventCount = 16;

constexpr int kItemBallGraphics = 59;   // OBJ_EVENT_GFX_ITEM_BALL
// Strength boulders and Rock Smash rocks are object events, so without naming
// them the field says only "Object here" — which is the difference between a
// puzzle and a wall for a blind player.
constexpr int kBreakableRockGraphics = 86;   // OBJ_EVENT_GFX_BREAKABLE_ROCK
constexpr int kCutTreeGraphics = 82;         // OBJ_EVENT_GFX_CUTTABLE_TREE
constexpr int kPushableBoulderGraphics = 87; // OBJ_EVENT_GFX_PUSHABLE_BOULDER
// The moving box in the opening truck is scenery, not a person: the game's own
// description when you press A on it is "The box is printed with a POKéMON
// logo...", so calling it a person sent the player looking for a face.
constexpr int kMovingBoxGraphics = 113;  // OBJ_EVENT_GFX_MOVING_BOX
// Object-event coords carry the field's MAP_OFFSET; warp events use map tiles.
constexpr int kMapOffset = 7;

// Shoal Cave's rooms: 24/46..51 plus the ice room at 24/83. The cave's tide is a
// save flag, not a room name - the map is called "Low Tide Entrance Room" either
// way, because that is the room's name and not the state it is in today.
bool shoal_cave_map(int mapGroup, int mapNum) {
    return mapGroup == 24 && ((mapNum >= 46 && mapNum <= 51) || mapNum == 83);
}

// Announcement policy.
// Four tiles, not two. A door noticed only when it was already inside two tiles
// was often never mentioned at all: a player walking a room's width hears
// nothing, reaches the wall, and has no idea which tile was the exit. Four is
// far enough to plan a two-step route to it and near enough to stay relevant.
constexpr int kWarpNoticeTiles = 4;
// A map line the cue layer dropped is retried for this many frames. It has to
// outlast the MapTransition cooldown (90 frames in emerald_cues.cpp): walking
// through a door and onto a warp, or the intro's own run of map loads, changes
// maps twice inside one cooldown, and a 30-frame retry gave up while the cue
// was still blocked, so the second room was never named.
constexpr int kMapRetryFrames = 120;
// A trainer's sight is one moment, but the cue can land inside the cue layer's
// 12-frame global gap (a door or a map line a fraction of a second earlier).
// One gap window of retries is enough: anything still refused after it is held
// by the same cue's own cooldown, which means it just sounded.
constexpr int kTrainerRetryFrames = 15;
// Nothing here repeats on a timer: a thing is described when it becomes what
// the player is next to or looking at, and silence means nothing changed.

struct Target {
    bool set = false;
    int mapGroup = -1, mapNum = -1;
    int x = 0, y = 0;
};

struct Announcer {
    int mapGroup = -1, mapNum = -1;
    bool have_map = false;
    int warp_index = -1;
    int warp_dist = 999;        // how far that exit was when it was announced
    int warp_frame = -100000;
    int npc_frame = -100000;
    int npc_dx = 999, npc_dy = 999, npc_kind = -1;   // who was last announced
    int look_x = -999, look_y = -999, look_kind = -1;  // what was looked at
    int conn_dir = -1;                                 // road edge already named
    int conn_frame = -100000;
    bool approached = false;    // gTrainerApproachedPlayer last frame, cue heard
    int trainer_retry = 0;      // frames left to retry a refused sight cue
    int tide_num = -1;          // Shoal Cave room whose tide was spoken
    int tide_high = -1;         // -1 unknown, 0 low, 1 high
    int frame = 0;
    // A map/tide line the cue layer dropped (cooldown or the global gap) is
    // retried for half a second. A map change happens once, so without this a
    // dropped cue was the only news of the new room and it never came again.
    char map_line[160] = {};
    int map_retry = 0;
};
Announcer g_ann;
Target g_target;

std::string join(const char* a, const std::string& b, const char* c) {
    return std::string(a) + b + c;
}

// Background-event kind to the facing it demands (0 = read from any side,
// -1 = not something the player reads: hidden items, secret bases).
// Facing codes are the object's own: 1 south, 2 north, 3 west, 4 east.
int bg_event_required_facing(int kind) {
    switch (kind) {
        case kBgFacingAny: return 0;
        case kBgFacingNorth: return 2;
        case kBgFacingSouth: return 1;
        case kBgFacingEast: return 4;
        case kBgFacingWest: return 3;
        default: return -1;
    }
}

const char* facing_word(int facing) {
    switch (facing) {
        case 1: return "south";
        case 2: return "north";
        case 3: return "west";
        case 4: return "east";
        default: return "nearby";
    }
}

}  // namespace

void facing_step(int facing, int* dx, int* dy) {
    int sx = 0, sy = 0;
    switch (facing) {
        case 1: sy = 1; break;    // south
        case 2: sy = -1; break;   // north
        case 3: sx = -1; break;   // west
        case 4: sx = 1; break;    // east
        default: break;
    }
    if (dx) *dx = sx;
    if (dy) *dy = sy;
}

const char* compass(int dx, int dy) {
    if (dx == 0 && dy == 0) return "here";
    if (dx == 0) return dy > 0 ? "south" : "north";
    if (dy == 0) return dx > 0 ? "east" : "west";
    if (dx > 0) return dy > 0 ? "south-east" : "north-east";
    return dy > 0 ? "south-west" : "north-west";
}

// A Strength boulder is an object event, not a map block, so the push is not a
// collision question alone: the boulder goes one tile away from the player, and
// what is on that tile (open ground, a hole, a wall, another object) is what a
// sighted player reads off the screen before deciding to push. A boulder behind
// another object looks open in the grid, so the object table is consulted too.
//
// The two coordinate spaces meet here and must not be confused: object events
// (and so bx/by below) are map tiles + MAP_OFFSET, while the map grid functions
// take plain map tiles. Reading the grid with an object coordinate looked seven
// tiles south-east of the boulder, which is why a boulder pinned against a wall
// in Trick House puzzle 4 still said "Push east: open".
static bool object_at(const Mem& m, int x, int y, int group, int num) {
    for (int i = 0; i < kEventCount; ++i) {
        const std::uint32_t e = addr::gObjectEvents + i * kEventSize;
        if ((m.u8(e + 0) & 0x01) == 0) continue;          // active
        if ((m.u8(e + 1) & 0x60) != 0) continue;          // invisible / off-screen
        if ((m.u8(e + 2) & 0x01) != 0) continue;          // isPlayer
        if (m.u8(e + kEventMapNum) != num) continue;
        if (m.u8(e + kEventMapGroup) != group) continue;
        if (m.s16(e + kEventCoords) == x && m.s16(e + kEventCoords + 2) == y)
            return true;
    }
    return false;
}

// 342 is HM04 Strength and 344 is HM06 Rock Smash, the two field moves an object
// puzzle needs; the bag's TM/HM pocket is the game's own answer to "do I have
// it", so the press is never invited when it cannot work.
static std::string boulder_line(const Mem& m, const NavState& n, int bx, int by,
                                int dx, int dy) {
    const char* dir = compass(dx, dy);
    const int px = dx > 0 ? 1 : dx < 0 ? -1 : 0;
    const int py = dy > 0 ? 1 : dy < 0 ? -1 : 0;
    // Object space -> map tiles, for the grid read only (object_at wants the
    // object coordinate it is given, because the object table uses that space).
    const int gx = bx + px - kMapOffset;
    const int gy = by + py - kMapOffset;
    std::string s = "Boulder ";
    s += dir;
    s += ". Push ";
    s += dir;
    s += ": ";
    if (map_tile_hole(m, gx, gy)) {
        s += "a hole in the floor.";
    } else if (object_at(m, bx + px, by + py, n.mapGroup, n.mapNum)) {
        s += "another object is in the way.";
    } else if (!map_tile_open(m, gx, gy)) {
        s += "a wall.";
    } else {
        s += "open.";
    }
    // A boulder's own state, not the floor's: standing one over a hole means the
    // next push may drop it out of reach, and the tile read of the hole says
    // nothing about the boulder sitting on it.
    if (map_tile_hole(m, bx - kMapOffset, by - kMapOffset))
        s += " It is standing on a hole.";
    // The field move needs three things: the HM, the badge, and a party member
    // that knows the move. The bag alone is the half-answer this line used to
    // give, and it said "You need Strength" to a player who had HM04 and was
    // being refused for the Heat Badge.
    if (!bag_has_tmhm(m, 342)) {
        s += " You need Strength.";
    } else if (!has_badge(m, kBadgeHeat)) {
        s += " You need the Heat Badge.";
    } else {
        s += " You have Strength.";
    }
    return s;
}

// HM01 Cut: the Trick House's first puzzle is built out of these, and the room
// announces it as "the CUT we just learned" with nothing saying where the trees
// are or whether the move is held.
static std::string cut_line(const Mem& m, int dx, int dy) {
    std::string s = "Cuttable tree ";
    s += compass(dx, dy);
    if (!bag_has_tmhm(m, 339))
        s += ". You need Cut.";
    else if (!has_badge(m, kBadgeStone))
        s += ". You need the Stone Badge.";
    else
        s += ". You have Cut.";
    return s;
}

static std::string rock_line(const Mem& m, int dx, int dy) {
    std::string s = "Cracked rock ";
    s += compass(dx, dy);
    // party_menu.c's field-move table pairs FIELD_MOVE_ROCK_SMASH with
    // FLAG_BADGE03_GET, and Wattson's own badge speech says the same ("With the
    // DYNAMO BADGE, POKéMON can use ROCK SMASH out of battle."). This line used
    // to name the Heat Badge, so it told a player holding the Dynamo Badge that
    // they could not smash the rock they in fact could.
    if (!bag_has_tmhm(m, 344))
        s += ". You need Rock Smash.";
    else if (!has_badge(m, kBadgeDynamo))
        s += ". You need the Dynamo Badge.";
    else
        s += ". You have Rock Smash.";
    return s;
}

bool read_nav(const Mem& m, NavState* out) {
    if (!out) return false;
    NavState& n = *out;
    n = NavState{};

    const std::uint32_t sb1 = m.u32(addr::gSaveBlock1Ptr);
    if (sb1 < 0x02000000u || sb1 >= 0x02040000u) return false;
    n.mapGroup = m.u8(sb1 + 4);
    n.mapNum = m.u8(sb1 + 5);

    const int id = m.u8(addr::gPlayerAvatar + 5);
    if (id >= kEventCount) return false;
    const std::uint32_t o = addr::gObjectEvents + id * kEventSize;
    n.x = m.s16(o + kEventCoords);
    n.y = m.s16(o + kEventCoords + 2);
    n.facing = m.u8(o + 0x18) & 0x0F;
    n.elevation = m.u8(o + kEventElevation) & 0x0F;
    n.ok = true;

    const std::uint32_t layout = m.u32(addr::gMapHeader + kMapLayoutPtr);

    // Warp events for this map (ROM tables pointed at by the RAM map header).
    // Routes have no warp entries at all, so a missing table must not skip the
    // facing probe below: what you are looking at matters on every map.
    const std::uint32_t events = m.u32(addr::gMapHeader + kMapEventsPtr);
    // A valid-looking ROM address can still point outside the loaded ROM (a
    // corrupt header, or a map from another build). Reading it used to decode
    // zeros as a real warp/connection table and invent a door at (0,0).
    const bool have_events = events >= 0x08000000u && m.ptr(events, 0x14);
    const int warp_count = have_events ? m.u8(events + kMapEventsWarpCount) : 0;
    const std::uint32_t warps = have_events ? m.u32(events + kMapEventsWarps) : 0;
    const bool have_warps = warps >= 0x08000000u &&
        m.ptr(warps, static_cast<std::size_t>(warp_count) * kWarpEventSize);

    n.warpCount = 0;
    for (int i = 0; have_warps && i < warp_count && n.warpCount < 8; ++i) {
        const std::uint32_t w = warps + static_cast<std::uint32_t>(i) * kWarpEventSize;
        WarpInfo info;
        info.x = m.s16(w + 0);
        info.y = m.s16(w + 2);
        info.elevation = m.u8(w + 4);
        info.warpId = m.u8(w + 5);
        info.mapNum = m.u8(w + 6);
        info.mapGroup = m.u8(w + 7);
        // Destination 127/127 is the game's "no warp here" filler entry (the
        // truck and several interior maps carry them); it is not an exit.
        if (info.mapGroup == 127 || info.mapNum == 127) continue;
        // A warp whose elevation differs from the tile the player stands on is
        // a floor change (stairs, ledge, cave mouth); same elevation is a door.
        info.stair = info.elevation != 0 && info.elevation != n.elevation;
        info.goesUp = info.elevation > n.elevation;
        n.warps[n.warpCount++] = info;
    }

    // Connecting maps: the road out of town is a map connection, not a warp.
    {
        const int width = layout ? static_cast<int>(m.u32(layout + 0x00)) : 0;
        const int height = layout ? static_cast<int>(m.u32(layout + 0x04)) : 0;
        const std::uint32_t table = m.u32(addr::gMapHeader + kMapConnectionsPtr);
        int count = 0;
        std::uint32_t entries = 0;
        if (table >= 0x08000000u && m.ptr(table, 8)) {
            count = static_cast<int>(m.u32(table));
            entries = m.u32(table + 4);
            if (count < 0 || count > 8 || entries < 0x08000000u ||
                !m.ptr(entries, static_cast<std::size_t>(count) * kMapConnectionSize))
                count = 0;
        }
        for (int i = 0; i < count; ++i) {
            const std::uint32_t c = entries + static_cast<std::uint32_t>(i) * kMapConnectionSize;
            NavState::ConnEdge e;
            e.direction = m.u8(c);
            e.mapGroup = m.u8(c + 8);
            e.mapNum = m.u8(c + 9);
            const int px = n.x - kMapOffset, py = n.y - kMapOffset;
            switch (e.direction) {
                case kConnNorth: e.dist = (height > 0) ? py : -1; break;
                case kConnSouth: e.dist = (height > 0) ? height - 1 - py : -1; break;
                case kConnWest:  e.dist = (width > 0) ? px : -1; break;
                case kConnEast:  e.dist = (width > 0) ? width - 1 - px : -1; break;
                default: e.dist = -1; break;   // dive/emerge: not a walkable edge
            }
            if (e.mapGroup == 127 || e.mapNum == 127) continue;
            n.conns[n.connCount++] = e;
        }
        // Say out loud what the header actually contained, once per map, when
        // asked: a silent zero here looks exactly like a map with no roads.
        static int dbg_group = -1, dbg_num = -1;
        if (std::getenv("EMERALD_NAV_DEBUG") && (dbg_group != n.mapGroup || dbg_num != n.mapNum)) {
            dbg_group = n.mapGroup;
            dbg_num = n.mapNum;
            std::fprintf(stderr,
                         "[emerald:a11y] conns: map (%d,%d) table=0x%08X count=%d "
                         "width=%d height=%d kept=%d\n",
                         n.mapGroup, n.mapNum, table, count, width, height, n.connCount);
            for (int i = 0; i < n.connCount; ++i)
                std::fprintf(stderr, "[emerald:a11y]   conn dir=%d -> map (%d,%d) dist=%d\n",
                             n.conns[i].direction, n.conns[i].mapGroup, n.conns[i].mapNum,
                             n.conns[i].dist);
        }
    }

    // Object-event coordinates are stored with the field's MAP_OFFSET (7) added
    // (InitObjectEventStateFromTemplate does `template->x + MAP_OFFSET`), while
    // warp events in the ROM table are plain map tiles. Compare in map space or
    // every warp looks seven tiles away and no door is ever in front of you.
    const int map_x = n.x - kMapOffset;
    const int map_y = n.y - kMapOffset;

    int best = -1, best_dist = 1 << 30;
    for (int i = 0; i < n.warpCount; ++i) {
        const int dx = n.warps[i].x - map_x;
        const int dy = n.warps[i].y - map_y;
        const int d = std::abs(dx) + std::abs(dy);
        if (d < best_dist) {
            best_dist = d;
            best = i;
        }
    }
    if (best >= 0) {
        n.nearestWarp = best;
        n.warpDx = n.warps[best].x - map_x;
        n.warpDy = n.warps[best].y - map_y;
        n.warpDist = best_dist;
    }

    // Closest person / item / interactive object on or beside the player.
    int npc_best = 1 << 30;
    for (int i = 0; i < kEventCount; ++i) {
        const std::uint32_t e = addr::gObjectEvents + i * kEventSize;
        const std::uint8_t flags0 = m.u8(e + 0);
        const std::uint8_t flags1 = m.u8(e + 1);
        const std::uint8_t flags2 = m.u8(e + 2);
        if ((flags0 & 0x01) == 0) continue;          // active
        if ((flags1 & 0x60) != 0) continue;          // invisible (0x20) / off-screen (0x40)
        if ((flags2 & 0x01) != 0) continue;          // isPlayer
        if (m.u8(e + kEventMapNum) != n.mapNum) continue;
        if (m.u8(e + kEventMapGroup) != n.mapGroup) continue;
        const int dx = m.s16(e + kEventCoords) - n.x;
        const int dy = m.s16(e + kEventCoords + 2) - n.y;
        const int d = std::abs(dx) + std::abs(dy);
        if (d > 1 || d >= npc_best) continue;        // adjacent only
        npc_best = d;
        n.npcDist = d;
        n.npcDx = dx;
        n.npcDy = dy;
        n.npcGraphics = m.u8(e + kEventGraphics);
        n.npcIsItem = n.npcGraphics == kItemBallGraphics;
        n.npcIsTrainer = m.u8(e + kEventTrainerType) != 0;
    }

    // What the player is looking at: one tile ahead, in the facing direction.
    int ldx = 0, ldy = 0;
    facing_step(n.facing, &ldx, &ldy);
    n.lookX = n.x + ldx;
    n.lookY = n.y + ldy;
    for (int i = 0; i < n.warpCount; ++i) {
        const WarpInfo& w = n.warps[i];
        if (w.x != n.lookX - kMapOffset || w.y != n.lookY - kMapOffset) continue;
        n.lookKind = w.stair ? (w.goesUp ? LookStairsUp : LookStairsDown) : LookDoor;
        break;
    }
    if (n.lookKind == LookNone) {
        for (int i = 0; i < kEventCount; ++i) {
            const std::uint32_t e = addr::gObjectEvents + i * kEventSize;
            const std::uint8_t flags0 = m.u8(e + 0);
            const std::uint8_t flags1 = m.u8(e + 1);
            const std::uint8_t flags2 = m.u8(e + 2);
            if ((flags0 & 0x01) == 0) continue;      // active
            if ((flags1 & 0x30) != 0) continue;      // invisible / off-screen
            if ((flags2 & 0x01) != 0) continue;      // isPlayer
            if (m.u8(e + kEventMapNum) != n.mapNum) continue;
            if (m.u8(e + kEventMapGroup) != n.mapGroup) continue;
            if (m.s16(e + kEventCoords) != n.lookX) continue;
            if (m.s16(e + kEventCoords + 2) != n.lookY) continue;
            n.lookGraphics = m.u8(e + kEventGraphics);
            const bool item = n.lookGraphics == kItemBallGraphics;
            const bool trainer = m.u8(e + kEventTrainerType) != 0;
            n.lookIsTrainer = trainer;
            n.lookKind = item ? LookItem : (trainer ? LookPerson : LookObject);
            break;
        }
    }

    // Background events: the things with no sprite that the game still lets you
    // read by pressing A — signs, the wall clock, the TV. Same rule the engine
    // uses (GetBackgroundEventAtPosition): the faced tile, the player's
    // elevation (or the record's own "any elevation" 0), and the authored
    // facing from the record's kind.
    if (n.lookKind == LookNone && have_events) {
        const int bg_count = m.u8(events + kMapEventsBgCount);
        const std::uint32_t bg_events = m.u32(events + kMapEventsBgEvents);
        for (int i = 0; bg_events >= 0x08000000u && i < bg_count &&
                        i < kBgEventCountMax; ++i) {
            const std::uint32_t b = bg_events + static_cast<std::uint32_t>(i) * kBgEventSize;
            if (m.u16(b + kBgEventX) != n.lookX - kMapOffset) continue;
            if (m.u16(b + kBgEventY) != n.lookY - kMapOffset) continue;
            const int elevation = m.u8(b + kBgEventElevation);
            if (elevation != 0 && elevation != n.elevation) continue;
            const int required = bg_event_required_facing(m.u8(b + kBgEventKind));
            if (required < 0) continue;
            if (required != 0 && required != n.facing) continue;
            if (m.u32(b + kBgEventScript) < 0x08000000u) continue;  // no script: inert
            n.lookKind = LookReadable;
            break;
        }
    }
    return n.ok;
}

std::string nav_exits_line(const NavState& n) {
    if (n.warpCount <= 0) return std::string();
    const int map_x = n.x - kMapOffset;
    const int map_y = n.y - kMapOffset;
    struct Exit { int dx, dy, dist; bool stair; bool up; };
    Exit list[8];
    int count = 0;
    for (int i = 0; i < n.warpCount && count < 8; ++i) {
        const int dx = n.warps[i].x - map_x;
        const int dy = n.warps[i].y - map_y;
        list[count++] = Exit{dx, dy, std::abs(dx) + std::abs(dy), n.warps[i].stair,
                             n.warps[i].goesUp};
    }
    // Nearest first: a player planning a route wants the short trip, and three
    // is as much as can be held in mind.
    for (int i = 1; i < count; ++i) {
        const Exit key = list[i];
        int j = i - 1;
        while (j >= 0 && list[j].dist > key.dist) {
            list[j + 1] = list[j];
            --j;
        }
        list[j + 1] = key;
    }
    std::string out = "Exits";
    int used = 0;
    for (int i = 0; i < count && used < 3; ++i) {
        const char* where = compass(list[i].dx, list[i].dy);
        // Name the kind. "Exits north 2, east 4" left a player unable to tell
        // which of those was the stairs and which the way out of the room; the
        // read key is the one place this list can be consulted at leisure.
        const char* kind = list[i].stair ? (list[i].up ? "stairs up " : "stairs down ") : "door ";
        // Two doors on the same wall read as noise ("north 3, north 5"), but a
        // door and the stairs beside it are different news.
        bool duplicate = false;
        for (int k = 0; k < i && !duplicate; ++k) {
            const char* other = list[k].stair ? (list[k].up ? "stairs up " : "stairs down ")
                                              : "door ";
            if (std::strcmp(compass(list[k].dx, list[k].dy), where) == 0 &&
                std::strcmp(other, kind) == 0) duplicate = true;
        }
        if (duplicate) continue;
        out += used ? ", " : " ";
        out += kind;
        out += where;
        out += " ";
        out += std::to_string(list[i].dist);
        ++used;
    }
    if (used == 0) return std::string();
    out += ".";
    return out;
}

std::string nav_json(const NavState& n) {
    std::string out = "{\"ok\":";
    out += n.ok ? "true" : "false";
    out += ",\"map\":[" + std::to_string(n.mapGroup) + "," + std::to_string(n.mapNum) + "]";
    out += ",\"x\":" + std::to_string(n.x) + ",\"y\":" + std::to_string(n.y);
    out += ",\"facing\":\"" + std::string(facing_word(n.facing)) + "\"";
    out += ",\"warp_count\":" + std::to_string(n.warpCount);
    out += ",\"warps\":[";
    for (int i = 0; i < n.warpCount; ++i) {
        if (i) out += ',';
        const WarpInfo& w = n.warps[i];
        out += "{\"x\":" + std::to_string(w.x) + ",\"y\":" + std::to_string(w.y) +
               ",\"elev\":" + std::to_string(w.elevation) + ",\"kind\":\"" +
               (w.stair ? (w.goesUp ? "stairs_up" : "stairs_down") : "door") +
               "\",\"dest\":[" + std::to_string(w.mapGroup) + "," +
               std::to_string(w.mapNum) + "]}";
    }
    out += "]";
    out += ",\"nearest_warp\":";
    if (n.nearestWarp < 0) {
        out += "null";
    } else {
        const WarpInfo& w = n.warps[n.nearestWarp];
        out += "{\"index\":" + std::to_string(n.nearestWarp);
        out += ",\"x\":" + std::to_string(w.x) + ",\"y\":" + std::to_string(w.y);
        out += ",\"kind\":\"";
        out += w.stair ? (w.goesUp ? "stairs_up" : "stairs_down") : "door";
        out += "\",\"direction\":\"" + std::string(compass(n.warpDx, n.warpDy)) + "\"";
        out += ",\"dist\":" + std::to_string(n.warpDist);
        out += ",\"dest\":[" + std::to_string(w.mapGroup) + "," +
               std::to_string(w.mapNum) + "]}";
    }
    out += ",\"look\":{\"kind\":\"";
    switch (n.lookKind) {
        case LookDoor: out += "door"; break;
        case LookStairsUp: out += "stairs_up"; break;
        case LookStairsDown: out += "stairs_down"; break;
        case LookPerson: out += "person"; break;
        case LookItem: out += "item"; break;
        case LookObject: out += "object"; break;
        case LookReadable: out += "readable"; break;
        default: out += "nothing"; break;
    }
    out += "\",\"x\":" + std::to_string(n.lookX) + ",\"y\":" + std::to_string(n.lookY);
    out += ",\"dir\":\"" + std::string(facing_word(n.facing)) + "\"}";
    if (n.npcDist > 0) {
        out += ",\"adjacent\":{\"kind\":\"";
        out += n.npcIsItem ? "item" : (n.npcIsTrainer ? "trainer" : "person");
        out += "\",\"direction\":\"" + std::string(compass(n.npcDx, n.npcDy)) + "\"";
        out += ",\"graphics\":" + std::to_string(n.npcGraphics) + "}";
    }
    out += "}";
    return out;
}

void nav_reset() {
    g_ann = Announcer{};
    g_ann.look_kind = -1;
    g_target = Target{};
}

void nav_set_target(int mapGroup, int mapNum, int x, int y) {
    g_target = Target{};
    g_target.set = true;
    g_target.mapGroup = mapGroup;
    g_target.mapNum = mapNum;
    g_target.x = x;
    g_target.y = y;
}

void nav_clear_target() { g_target = Target{}; }

void nav_frame(const emerald::touch::SceneState& scene, const Mem& m) {
    ++g_ann.frame;
    if (scene.kind != emerald::touch::SceneKind::Overworld) {
        // Leaving the field forgets wording so the next entry restates it.
        g_ann.warp_index = -1;
        return;
    }
    if (scene.menu.live) return;   // a menu is up: the player is not walking
    // A message box means the player is reading (listening to) dialogue. Saying
    // "Object here" over the top of a conversation is the quickest way to make
    // the game unlistenable, so the room stays quiet until the box closes.
    if (m.u8(addr::sFieldMessageBoxMode) != 0) return;

    NavState n;
    if (!read_nav(m, &n) || !n.ok) return;

    // Retry a room announcement the cue layer refused a moment ago. Safe to
    // repeat: the text is fixed and it only runs until the cue sounds.
    if (g_ann.map_retry > 0) {
        if (play_cue(Cue::MapTransition, g_ann.map_line))
            g_ann.map_retry = 0;
        else if (--g_ann.map_retry == 0)
            g_ann.map_line[0] = '\0';
    }
    const auto map_cue = [](const char* text) {
        if (!play_cue(Cue::MapTransition, text)) {
            std::snprintf(g_ann.map_line, sizeof(g_ann.map_line), "%s", text);
            g_ann.map_retry = kMapRetryFrames;
        }
    };

    // ── New area ─────────────────────────────────────────────────────────
    if (!g_ann.have_map || n.mapGroup != g_ann.mapGroup || n.mapNum != g_ann.mapNum) {
        const bool first = !g_ann.have_map;
        g_ann.have_map = true;
        g_ann.mapGroup = n.mapGroup;
        g_ann.mapNum = n.mapNum;
        g_ann.warp_index = -1;
        // Shoal Cave's rooms are named "Low Tide" whatever the tide is doing,
        // because that is the room's name and not its state. FLAG_SYS_SHOAL_TIDE
        // is what the cave's own scripts test to pick which rooms exist, so the
        // state is read here and said in the same breath as the room, or a
        // player hears an area name that is missing the one fact that matters.
        const bool shoal = shoal_cave_map(n.mapGroup, n.mapNum);
        const bool high = shoal && flag_set(m, kFlagShoalTide);
        {
            // "New area." alone tells a player that something changed and not
            // what: walking into a house, a Centre and a gym all sounded the
            // same. The name comes from the compiled table, because the guest
            // keeps none.
            //
            // The first map of a session is named too, without "New area.":
            // the session starts inside the moving truck, so staying silent
            // there meant the opening room had no name at all and the player
            // began the game nowhere in particular. A name it is; a change it
            // is not.
            const char* name = map_name_spoken(n.mapGroup, n.mapNum);
            char line[200] = {};
            if (name)
                std::snprintf(line, sizeof(line), first ? "%s." : "New area. %s.", name);
            else if (!first)
                std::snprintf(line, sizeof(line), "New area.");
            if (shoal) {
                std::strncat(line,
                            high ? " High tide. The lower cave is flooded."
                                 : " Low tide. The lower cave is open.",
                            sizeof(line) - std::strlen(line) - 1);
            }
            // The room's exits, not just the closest one: a sighted player sees
            // every door on the screen at once, and "where can I leave from
            // here" is the question a new room raises.
            const std::string exits = nav_exits_line(n);
            if (!exits.empty()) {
                std::strncat(line, " ", sizeof(line) - std::strlen(line) - 1);
                std::strncat(line, exits.c_str(), sizeof(line) - std::strlen(line) - 1);
            }
            if (line[0]) map_cue(line);
        }
        g_ann.tide_num = shoal ? n.mapNum : -1;
        g_ann.tide_high = shoal ? (high ? 1 : 0) : -1;
    }

    // ── A trainer's line of sight ────────────────────────────────────────
    // The engine latches gTrainerApproachedPlayer the frame a trainer sees the
    // player, then runs the approach script. Until now the first news of a
    // battle was the intro line, with no beat to get ready - the one moment in
    // the field a sighted player reacts to before anything is said.
    {
        const bool approached = m.u8(addr::gTrainerApproachedPlayer) != 0;
        if (!approached) {
            g_ann.approached = false;
            g_ann.trainer_retry = 0;
        } else if (!g_ann.approached) {
            // Remembered only once the cue sounded. A sighting that coincided
            // with a door or map cue used to be marked "announced" by the
            // refused call, so the one warning before the battle was lost.
            if (play_cue(Cue::Trainer, "A trainer has seen you.")) {
                g_ann.approached = true;
                g_ann.trainer_retry = 0;
            } else if (g_ann.trainer_retry == 0) {
                g_ann.trainer_retry = kTrainerRetryFrames;
            } else if (--g_ann.trainer_retry == 0) {
                // Still refused after a full gap window: the Trainer cooldown
                // is what holds it, and that means this cue sounded moments
                // ago. Treat it as heard instead of repeating it.
                g_ann.approached = true;
            }
        }
    }

    // ── Shoal Cave's tide, if it turns while the player is inside ────────
    // The flag is refreshed from the clock outdoors, so it normally changes
    // between visits rather than underfoot - but a save written by a harness or
    // a very long stay can flip it, and then the rooms below change too. The
    // entrance line already carried the state, so this only speaks a change.
    if (shoal_cave_map(n.mapGroup, n.mapNum)) {
        const bool high = flag_set(m, kFlagShoalTide);
        if (g_ann.tide_num == n.mapNum && g_ann.tide_high != (high ? 1 : 0)) {
            g_ann.tide_high = high ? 1 : 0;
            map_cue(high ? "The tide has come in. The lower cave is flooded."
                         : "The tide has gone out. The lower cave is open.");
        }
    }

    // ── Which way leads onward ───────────────────────────────────────────
    // A town's exits are map connections, not warps, so "which road goes
    // where" was the one travel question the mod could not answer. Name the
    // road and its compass side while the player is standing at that edge.
    {
        int pick = -1, best = kConnNoticeTiles + 1;
        for (int i = 0; i < n.connCount; ++i) {
            const int d = n.conns[i].dist;
            if (d >= 0 && d <= kConnNoticeTiles && d < best) {
                best = d;
                pick = i;
            }
        }
        if (pick >= 0) {
            const int dir = n.conns[pick].direction;
            if (g_ann.conn_dir != dir || g_ann.frame - g_ann.conn_frame > 900) {
                const char* word = dir == kConnNorth ? "north"
                                 : dir == kConnSouth ? "south"
                                 : dir == kConnWest ? "west" : "east";
                const char* name = map_name_spoken(n.conns[pick].mapGroup,
                                                   n.conns[pick].mapNum);
                char line[96];
                if (name)
                    std::snprintf(line, sizeof(line), "%s %s.", name, word);
                else
                    std::snprintf(line, sizeof(line), "An opening %s.", word);
                if (play_cue(Cue::MapTransition, line)) {
                    g_ann.conn_dir = dir;      // only when it was really said
                    g_ann.conn_frame = g_ann.frame;
                }
            }
        } else {
            g_ann.conn_dir = -1;    // walked away from the edge: name it again
        }
    }

    // ── Navigation target ───────────────────────────────────────────────
    if (g_target.set && n.mapGroup == g_target.mapGroup &&
        n.mapNum == g_target.mapNum && n.x == g_target.x && n.y == g_target.y) {
        // Only clear the target once the arrival was actually spoken: a cue
        // dropped by a cooldown would otherwise be lost for good.
        if (play_cue(Cue::Target, "You have arrived.")) g_target.set = false;
    }

    // ── What the player is looking at ───────────────────────────────────
    // Only the tile in front: turn to a door and it says so, stand with your
    // back to it and it says nothing. The key includes the tile so walking
    // along a wall of doors does not repeat the same one.
    const bool look_changed = n.lookKind != g_ann.look_kind ||
                              n.lookX != g_ann.look_x || n.lookY != g_ann.look_y;
    if (look_changed) {
        bool announced = false;
        // The thing in front has a side; its cue arrives on that side, so the
        // direction is heard even when the spoken line is buried in game audio.
        const int pan = pan_for(n.lookX - n.x);
        switch (n.lookKind) {
            case LookDoor: {
                // Name the destination, so a door is a decision and not a
                // guess: standing in a town's doorway, "where does this go?"
                // is the question a sighted player answers from the sign.
                const char* dest = nullptr;
                for (int i = 0; i < n.warpCount; ++i) {
                    if (n.warps[i].x == n.lookX - kMapOffset &&
                        n.warps[i].y == n.lookY - kMapOffset) {
                        dest = map_name_spoken(n.warps[i].mapGroup, n.warps[i].mapNum);
                        break;
                    }
                }
                std::string say = "Door here.";
                if (dest) say += std::string(" Leads to ") + dest + ".";
                say += " Walk into it.";
                announced = play_cue(Cue::Door, say.c_str(), pan);
                break;
            }
            case LookStairsUp:
                announced = play_cue(Cue::StairsUp, "Stairs up here. Walk onto them.", pan);
                break;
            case LookStairsDown:
                announced = play_cue(Cue::StairsDown, "Stairs down here. Walk onto them.", pan);
                break;
            case LookPerson:
                // A trainer gets its own sound: "someone here" and "someone
                // who will challenge you" are different news.
                if (n.lookIsTrainer) {
                    announced = play_cue(Cue::Trainer, "Trainer here. Press A to talk.", pan);
                } else {
                    // Name the kind when the sprite says it: "Nurse here" is
                    // worth more than "Person here" when you are looking for
                    // the counter. Unknown graphics stay a person.
                    const char* kind = sprite_spoken(n.lookGraphics);
                    const std::string say =
                        std::string(kind ? kind : "Person") + " here. Press A to talk.";
                    announced = play_cue(Cue::Npc, say.c_str(), pan);
                }
                break;
            case LookItem:
                announced = play_cue(Cue::Item, "Item here. Press A to pick it up.", pan);
                break;
            case LookObject:
                if (n.lookGraphics == kPushableBoulderGraphics) {
                    int fx = 0, fy = 0;
                    facing_step(n.facing, &fx, &fy);
                    const std::string say =
                        boulder_line(m, n, n.lookX, n.lookY, fx, fy);
                    announced = play_cue(Cue::Boulder, say.c_str(), pan);
                } else if (n.lookGraphics == kBreakableRockGraphics) {
                    int fx = 0, fy = 0;
                    facing_step(n.facing, &fx, &fy);
                    const std::string say = rock_line(m, fx, fy);
                    announced = play_cue(Cue::Object, say.c_str(), pan);
                } else if (n.lookGraphics == kCutTreeGraphics) {
                    int fx = 0, fy = 0;
                    facing_step(n.facing, &fx, &fy);
                    const std::string say = cut_line(m, fx, fy);
                    announced = play_cue(Cue::Object, say.c_str(), pan);
                } else {
                    announced = play_cue(Cue::Object, "Object here. Press A.", pan);
                }
                break;
            case LookReadable:
                // A sign, the wall clock, the TV: the game has text for it but
                // no sprite, so naming the kind would be a guess. What matters
                // is that there is something to read on this tile. Its own
                // sound keeps it apart from the things you interact with.
                announced = play_cue(Cue::Sign, "Something to read here. Press A.", pan);
                break;
            default:
                announced = true;   // nothing in front: nothing to wait for
                break;
        }
        // The look is remembered only once its cue actually sounded. A cue
        // dropped by its cooldown or by the global gap (walking out of a door
        // and straight up to a sign puts both in the same fraction of a second)
        // used to be recorded as announced anyway and was then never retried:
        // the sign stood there in silence for as long as the player stayed.
        // The Target cue below already worked this way.
        if (announced) {
            g_ann.look_kind = n.lookKind;
            g_ann.look_x = n.lookX;
            g_ann.look_y = n.lookY;
        }
    }

    // The facing line already covers whatever is directly in front, so the
    // longer-range hints below skip that one and describe the rest.
    const bool look_is_warp = n.nearestWarp >= 0 && n.lookKind != LookNone &&
        n.warps[n.nearestWarp].x == n.lookX - kMapOffset &&
        n.warps[n.nearestWarp].y == n.lookY - kMapOffset;
    const bool look_is_npc = n.npcDist > 0 && n.lookKind != LookNone &&
        n.lookX == n.x + n.npcDx && n.lookY == n.y + n.npcDy;

    // ── Exits ────────────────────────────────────────────────────────────
    if (n.nearestWarp >= 0 && n.warpDist <= kWarpNoticeTiles && !look_is_warp) {
        const WarpInfo& w = n.warps[n.nearestWarp];
        // Announce when the nearest exit changes, and again each time it gets
        // closer: one mention at the far edge of notice range left a player
        // walking four tiles with nothing said, arriving at the wall without
        // knowing which tile was the door or the stairs.
        const bool again = n.nearestWarp != g_ann.warp_index || n.warpDist < g_ann.warp_dist;
        if (again) {
            // Recorded only when the cue sounded, for the same reason as the
            // facing line: a door announced on the frame a map cue was still
            // inside the global gap used to be marked "known" and then never
            // tried again until the player walked away and came back.
            auto remember = [&]() {
                g_ann.warp_index = n.nearestWarp;
                g_ann.warp_dist = n.warpDist;
                g_ann.warp_frame = g_ann.frame;
            };
            const std::string where = compass(n.warpDx, n.warpDy);
            const std::string steps = n.warpDist == 1
                ? std::string("one step ")
                : (n.warpDist == 2 ? std::string("two steps ") : std::string());
            if (w.stair) {
                // Say up or down, and how to use it. Emerald's stairs are
                // walk-on: a player told only "stairs" stood next to them
                // pressing A.
                const std::string say = join(
                    "Stairs ", std::string(w.goesUp ? "up, " : "down, ") + steps + where +
                    ". Walk onto them.", "");
                if (play_cue(w.goesUp ? Cue::StairsUp : Cue::StairsDown, say.c_str(),
                             pan_for(n.warpDx))) remember();
            } else {
                std::string say = join("Door ", steps + where + ".", "");
                const char* dest = map_name_spoken(w.mapGroup, w.mapNum);
                if (dest) say += std::string(" Leads to ") + dest + ".";
                // Doors are walk-on warps too. "Press A to exit" sent players
                // pressing A at a door that only opens under their feet.
                say += " Walk into it.";
                if (play_cue(Cue::Door, say.c_str(), pan_for(n.warpDx))) remember();
            }
        }
    } else if (n.nearestWarp >= 0 && n.warpDist > kWarpNoticeTiles + 1) {
        g_ann.warp_index = -1;   // walked away: re-announce on the next approach
    }

    // ── People, items and interactive objects ────────────────────────────
    const int npc_kind = n.npcIsItem ? 2 : (n.npcIsTrainer ? 1 : 0);
    const bool npc_changed = n.npcDist > 0 &&
        (n.npcDx != g_ann.npc_dx || n.npcDy != g_ann.npc_dy || npc_kind != g_ann.npc_kind);
    if (look_is_npc) {
        g_ann.npc_dx = n.npcDx;      // the facing line has it; don't repeat it
        g_ann.npc_dy = n.npcDy;
        g_ann.npc_kind = npc_kind;
    }
    if (n.npcDist > 0 && !look_is_npc && npc_changed) {
        // Same rule again: a person or object is remembered only once its cue
        // sounded, or a cue dropped by the gap is lost until the player moves.
        auto remember = [&]() {
            g_ann.npc_frame = g_ann.frame;
            g_ann.npc_dx = n.npcDx;
            g_ann.npc_dy = n.npcDy;
            g_ann.npc_kind = npc_kind;
        };
        const std::string where = compass(n.npcDx, n.npcDy);
        const int pan = pan_for(n.npcDx);
        const char* kind = sprite_spoken(n.npcGraphics);
        if (n.npcIsItem) {
            const std::string say =
                join("Item ", where + ". Press A to pick it up.", "");
            if (play_cue(Cue::Item, say.c_str(), pan)) remember();
        } else if (n.npcIsTrainer) {
            const std::string say = join("Trainer ", where + ". Press A to talk.", "");
            if (play_cue(Cue::Trainer, say.c_str(), pan)) remember();
        } else if (n.npcGraphics == kMovingBoxGraphics) {
            const std::string say = join("Box ", where + ". Press A.", "");
            if (play_cue(Cue::Object, say.c_str(), pan)) remember();
        } else if (n.npcGraphics == kPushableBoulderGraphics) {
            const std::string say =
                boulder_line(m, n, n.x + n.npcDx, n.y + n.npcDy, n.npcDx, n.npcDy);
            if (play_cue(Cue::Boulder, say.c_str(), pan)) remember();
        } else if (n.npcGraphics == kCutTreeGraphics) {
            const std::string say = cut_line(m, n.npcDx, n.npcDy);
            if (play_cue(Cue::Object, say.c_str(), pan)) remember();
        } else if (n.npcGraphics == kBreakableRockGraphics) {
            const std::string say = rock_line(m, n.npcDx, n.npcDy);
            if (play_cue(Cue::Object, say.c_str(), pan)) remember();
        } else {
            const std::string say =
                join(kind ? kind : "Person", where + ". Press A to talk.", "");
            if (play_cue(Cue::Npc, say.c_str(), pan)) remember();
        }
    }
}

}  // namespace emerald::accessibility
