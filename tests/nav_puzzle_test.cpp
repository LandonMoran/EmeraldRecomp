// nav_puzzle_test.cpp — drives the real navigation and puzzle layers against a
// synthetic guest, so the rules they encode are tested as behaviour and not as
// source text.
//
// The two production files are linked in unchanged:
//   src/accessibility/emerald_nav.cpp
//   src/accessibility/emerald_puzzle.cpp
// plus the modules they call (cues, the map-name table, terrain, Trick House).
// Only four things are supplied by this file: the guest's memory image, the
// touch core, the spoken sink, and nothing else. The engine headers those
// translation units include are shimmed in tests/stubs (see that directory);
// the shipped game builds them against the real engine, so a drift between the
// shim and the engine can only affect this test, never the product.
//
// Regressions covered, each of which failed on the previous code:
//   1. The first map of a session was never named. A session starts inside the
//      moving truck, so the opening room had no name at all ("truck scene not
//      clear"). Now it is named, without the "New area." wording.
//   2. A map line dropped by the cue layer was retried for 30 frames while the
//      MapTransition cooldown is 90, so two map changes inside one cooldown
//      lost the second room forever.
//   3. A ledge or a pit set "this map has a puzzle" regardless of map type, so
//      an outdoor route with a ledge and a story trigger on its coord-event
//      list announced "Step plate two steps north." The indoor gate is now
//      applied wherever that flag is set, and checked again at the trigger
//      readout.
//   4. The layers are read-only: 300 frames of both leave EWRAM, IWRAM and ROM
//      byte-identical, so they cannot be the source of dropped input.
//
// Build: g++ -std=c++20 -Isrc -Itests/stubs tests/nav_puzzle_test.cpp \
//            src/accessibility/emerald_{nav,puzzle,cues,map_names,terrain,trick_house}.cpp

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "accessibility/emerald_a11y.h"
#include "accessibility/emerald_cues.h"
#include "accessibility/emerald_nav.h"
#include "accessibility/emerald_puzzle.h"
#include "accessibility/emerald_sprites.h"
#include "touch/emerald_guest.h"
#include "touch/emerald_scene.h"
#include "touch/emerald_touch.h"

namespace a11y = emerald::accessibility;
using emerald::guest::Mem;

// ── Sink ─────────────────────────────────────────────────────────────────

static std::vector<std::string> g_said;
static std::vector<std::string> g_assets;

namespace emerald::accessibility {
void speak_now(const char* text, bool, bool) {
    if (text && *text) g_said.push_back(text);
}
}  // namespace emerald::accessibility

// ── Guest image ──────────────────────────────────────────────────────────
//
// Addresses are the ones src/touch/emerald_guest.h documents, from the pinned
// pret/pokeemerald build of the USA ROM.

static std::vector<std::uint8_t> g_ew(0x40000);
static std::vector<std::uint8_t> g_iw(0x8000);
static std::vector<std::uint8_t> g_rom(0x100000);

namespace emerald::guest {
Mem Mem::current() {
    Mem m;
    m.ewram = g_ew.data();
    m.iwram = g_iw.data();
    m.rom = g_rom.data();
    m.rom_size = g_rom.size();
    m.io = g_ew.data();
    return m;
}
}  // namespace emerald::guest

namespace emerald::touch {
Core& core() {
    static Core c;
    return c;
}
}  // namespace emerald::touch

namespace {

constexpr std::uint32_t kSaveBlock1 = 0x02000000;   // where the pointer points
constexpr std::uint32_t kSaveBlock1Ptr = 0x03005D8C;
constexpr std::uint32_t kObjectEvents = 0x02037350;  // 16 x 0x24
constexpr std::uint32_t kPlayerAvatar = 0x02037590;
constexpr std::uint32_t kMapHeader = 0x02037318;
constexpr std::uint32_t kBackupLayout = 0x03005DC0;
constexpr std::uint32_t kMessageBoxMode = 0x020375BC;
constexpr std::uint32_t kLocalTime = 0x03005CF8;

std::uint8_t* at(std::uint32_t a) {
    if (a >= 0x02000000u && a < 0x02040000u) return g_ew.data() + (a - 0x02000000u);
    if (a >= 0x03000000u && a < 0x03008000u) return g_iw.data() + (a - 0x03000000u);
    return g_rom.data() + (a - 0x08000000u);
}
void w8(std::uint32_t a, unsigned v) { *at(a) = static_cast<std::uint8_t>(v); }
void w16(std::uint32_t a, unsigned v) { *at(a) = v & 0xFF; *at(a + 1) = (v >> 8) & 0xFF; }
void w32(std::uint32_t a, std::uint32_t v) {
    w16(a, v & 0xFFFF);
    w16(a + 2, v >> 16);
}
std::uint32_t r32(std::uint32_t a) {
    return *at(a) | (static_cast<std::uint32_t>(*at(a + 1)) << 8) |
           (static_cast<std::uint32_t>(*at(a + 2)) << 16) |
           (static_cast<std::uint32_t>(*at(a + 3)) << 24);
}

std::uint32_t g_rom_top = 0x08001000;
std::uint32_t rom_alloc(std::size_t n) {
    const std::uint32_t p = g_rom_top;
    g_rom_top = (g_rom_top + static_cast<std::uint32_t>(n) + 3u) & ~3u;
    return p;
}

// The room currently installed, for the test to paint tiles into.
std::uint32_t g_grid = 0, g_attributes = 0;
int g_width = 0, g_height = 0;

// Metatile 1 is the game's ordinary floor tile; block = metatile | collision<<10
// | elevation<<12.
constexpr unsigned kFloorBlock = 1;
constexpr int kMbJumpNorth = 0x3A;   // include/constants/metatile_behaviors.h
constexpr int kMbNormal = 0x00;
constexpr int kMapTypeIndoor = 8;    // MAP_TYPE_INDOOR, map header +0x17

void reset_guest() {
    std::memset(g_ew.data(), 0, g_ew.size());
    std::memset(g_iw.data(), 0, g_iw.size());
    std::memset(g_rom.data(), 0, g_rom.size());
    g_rom_top = 0x08001000;
    g_said.clear();
    g_assets.clear();
    // The game's clock is invalid until RtcCalcLocalTime runs; the layer must
    // then stay quiet about the time of day.
    w8(kLocalTime + 2, 25);
}

// Build a map of `width` x `height` floor tiles, indoor or not, optionally with
// one coord event (story trigger indoors, cutscene trigger outdoors) two tiles
// north of the tile the tests stand on.
void build_room(int group, int num, int mapType, int width, int height,
                bool with_trigger) {
    const std::uint32_t layout = rom_alloc(0x20);
    const std::uint32_t grid = rom_alloc(static_cast<std::size_t>(width * height) * 2);
    for (int i = 0; i < width * height; ++i) w16(grid + static_cast<std::uint32_t>(i) * 2, kFloorBlock);
    const std::uint32_t tileset = rom_alloc(0x14);         // struct Tileset
    const std::uint32_t attributes = rom_alloc(1024 * 2);  // 1024 metatiles
    w32(tileset + 0x10, attributes);                       // metatileAttributes

    w32(layout + 0x00, static_cast<std::uint32_t>(width));
    w32(layout + 0x04, static_cast<std::uint32_t>(height));
    w32(layout + 0x08, 0);   // border
    w32(layout + 0x0C, grid);
    w32(layout + 0x10, tileset);   // primary
    w32(layout + 0x14, tileset);   // secondary (same table: behaviour only)

    const std::uint32_t events = rom_alloc(0x14);   // struct MapEvents
    if (with_trigger) {
        const std::uint32_t coord = rom_alloc(16);
        w16(coord + 0, 5);   // x
        w16(coord + 2, 3);   // y: two tiles north of (5,5)
        w8(coord + 4, 0);    // ELEVATION_TRANSITION: matches any elevation
        // A puzzle mechanism, not a story var: the layer only treats a
        // coord event as a floor plate when its var is in the mechanism range
        // (0x4000-0x400F). Var 2 is a cutscene trigger, so the old fixture
        // described a room the layer is right to ignore.
        w16(coord + 6, 0x4000);
        w8(events + 2, 1);   // coordEventCount
        w32(events + 0x0C, coord);
    }

    w32(kMapHeader + 0x00, layout);
    w32(kMapHeader + 0x04, events);
    w8(kMapHeader + 0x17, static_cast<unsigned>(mapType));
    w32(kBackupLayout, 0);   // no setmetatile copy: read the ROM layout

    g_grid = grid;
    g_attributes = attributes;
    g_width = width;
    g_height = height;
    w32(kSaveBlock1Ptr, kSaveBlock1);
    w8(kSaveBlock1 + 4, static_cast<unsigned>(group));
    w8(kSaveBlock1 + 5, static_cast<unsigned>(num));
}

void set_tile(int x, int y, unsigned metatile) {
    w16(g_grid + static_cast<std::uint32_t>((y * g_width + x) * 2), metatile);
}
void set_behavior(unsigned metatile, int behavior) {
    const int index = metatile < 512 ? static_cast<int>(metatile)
                                     : static_cast<int>(metatile) - 512;
    w16(g_attributes + static_cast<std::uint32_t>(index * 2),
        static_cast<unsigned>(behavior));
}

// SaveBlock1.pos is the map tile; object-event coords carry MAP_OFFSET (7).
void set_player(int x, int y, int facing) {
    w16(kSaveBlock1 + 0, static_cast<unsigned>(x));
    w16(kSaveBlock1 + 2, static_cast<unsigned>(y));
    w8(kPlayerAvatar + 5, 0);   // objectEventId of the player
    const std::uint32_t o = kObjectEvents;
    w8(o + 0x00, 1);            // active
    w8(o + 0x02, 1);            // isPlayer
    w8(o + 0x09, *at(kSaveBlock1 + 5));
    w8(o + 0x0A, *at(kSaveBlock1 + 4));
    w8(o + 0x0B, 0);            // elevation
    w16(o + 0x10, static_cast<unsigned>(x + 7));
    w16(o + 0x12, static_cast<unsigned>(y + 7));
    w8(o + 0x18, static_cast<unsigned>(facing) & 0x0F);
    w8(kMessageBoxMode, 0);
}

void set_elevation(int elev) {
    w8(kObjectEvents + 0x0B, static_cast<unsigned>(elev) & 0x0F);
}

struct TestWarp {
    int x, y, elev, id, mapNum, mapGroup;
};

void set_warps(const TestWarp* specs, int count) {
    const std::uint32_t events = r32(kMapHeader + 0x04);
    const std::uint32_t table = rom_alloc(static_cast<std::size_t>(count) * 8);
    for (int i = 0; i < count; ++i) {
        const std::uint32_t w = table + static_cast<std::uint32_t>(i) * 8;
        w16(w + 0, static_cast<unsigned>(specs[i].x));
        w16(w + 2, static_cast<unsigned>(specs[i].y));
        w8(w + 4, static_cast<unsigned>(specs[i].elev));
        w8(w + 5, static_cast<unsigned>(specs[i].id));
        w8(w + 6, static_cast<unsigned>(specs[i].mapNum));
        w8(w + 7, static_cast<unsigned>(specs[i].mapGroup));
    }
    w8(events + 1, static_cast<unsigned>(count));
    w32(events + 8, table);
}

void set_sign(int x, int y) {
    const std::uint32_t events = r32(kMapHeader + 0x04);
    const std::uint32_t bg = rom_alloc(12);
    w16(bg + 0, static_cast<unsigned>(x));
    w16(bg + 2, static_cast<unsigned>(y));
    w8(bg + 4, 0);             // any elevation
    w8(bg + 5, 0);             // readable from any side
    w32(bg + 8, 0x08002000);   // a script pointer, so the sign is not inert
    w8(events + 3, 1);
    w32(events + 0x10, bg);
}

void set_map_id(int group, int num) {
    w8(kSaveBlock1 + 4, static_cast<unsigned>(group));
    w8(kSaveBlock1 + 5, static_cast<unsigned>(num));
    w8(kObjectEvents + 0x09, static_cast<unsigned>(num));
    w8(kObjectEvents + 0x0A, static_cast<unsigned>(group));
}

emerald::touch::SceneState field_scene() {
    emerald::touch::SceneState s;
    s.kind = emerald::touch::SceneKind::Overworld;
    return s;
}

bool said_contains(const char* needle) {
    for (const std::string& s : g_said)
        if (s.find(needle) != std::string::npos) return true;
    return false;
}

bool cued(const char* asset) {
    for (const std::string& value : g_assets)
        if (value == asset) return true;
    return false;
}

int said_count(const char* needle) {
    int n = 0;
    for (const std::string& s : g_said)
        if (s.find(needle) != std::string::npos) ++n;
    return n;
}

int asset_count(const char* asset) {
    int n = 0;
    for (const std::string& a : g_assets)
        if (a == asset) ++n;
    return n;
}

std::string said_log() {
    std::string all;
    for (const std::string& s : g_said) {
        if (!all.empty()) all += " / ";
        all += s;
    }
    return all;
}

int g_checks = 0, g_fails = 0;
void check(bool ok, const char* what) {
    ++g_checks;
    if (!ok) {
        ++g_fails;
        std::printf("FAIL %s\n", what);
    }
}
void check_said(bool want, const char* needle, const char* what) {
    const bool has = said_contains(needle);
    ++g_checks;
    if (has != want) {
        ++g_fails;
        std::printf("FAIL %s (wanted %s\"%s\"; said: %s)\n", what,
                    want ? "" : "no ", needle, said_log().c_str());
    }
}

std::uint64_t hash_memory() {
    std::uint64_t h = 1469598103934665603ull;
    for (std::uint8_t b : g_ew) { h ^= b; h *= 1099511628211ull; }
    for (std::uint8_t b : g_iw) { h ^= b; h *= 1099511628211ull; }
    for (std::uint8_t b : g_rom) { h ^= b; h *= 1099511628211ull; }
    return h;
}

}  // namespace

int main() {
    a11y::install_cue_sink([](const char* asset, const char*, int, int) {
        if (asset) g_assets.push_back(asset);
    });

    // Warp records identify destinations, while the tile behavior identifies
    // how they are used. A real exit may occur after the eighth record.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(0, 0, 1, 20, 12, false);
        set_player(10, 5, 2);
        const auto events = r32(kMapHeader + 4);
        const auto warps = rom_alloc(10 * 8);
        w8(events + 1, 10);
        w32(events + 8, warps);
        for (int i = 0; i < 10; ++i) {
            const auto w = warps + i * 8;
            w16(w, 0); w16(w + 2, 0);
            w8(w + 4, 3); w8(w + 6, 2); w8(w + 7, 0);
        }
        w16(warps + 9 * 8, 10); w16(warps + 9 * 8 + 2, 4);
        w8(warps + 9 * 8 + 4, 3);
        set_tile(10, 4, 2);
        set_behavior(2, 0x69); // animated door
        a11y::NavState n;
        check(a11y::read_nav(Mem::current(), &n), "warp fixture is readable");
        check(n.warpCount == 10 && n.nearestWarp == 9,
              "nearby exit after the eighth record is not discarded");
        check(n.warps[n.nearestWarp].kind == a11y::WarpKind::Door,
              "a door authored at elevation 3 is still a door");
        const auto s = field_scene();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Door ahead. Leads to Mauville City. Walk north into it.",
                   "faced door names its destination and the movement to use it");
        check_said(false, "Press A to exit", "door does not instruct a useless A press");

        w8(warps + 9 * 8 + 6, 1);
        w8(warps + 9 * 8 + 7, 1);
        set_behavior(2, 0x61);
        a11y::nav_reset();
        a11y::cues_reset();
        g_said.clear();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Ladder ahead. Leads to Littleroot Town Brendans House, floor 2.",
                   "floor metadata distinguishes same-named destinations");
        check(cued("ladder"), "faced ladder emits its own cue");

        set_behavior(2, 0x61); // ladder, dynamic destination
        w8(warps + 9 * 8 + 6, 127);
        w8(warps + 9 * 8 + 7, 127);
        a11y::nav_reset();
        a11y::cues_reset();
        g_said.clear();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Ladder ahead. Walk onto it.",
                   "dynamic destination ladder is announced without inventing a floor");
        check_said(false, "Stairs up", "ladder direction is not guessed from elevation");

        set_behavior(2, 0x6B); // down escalator
        a11y::nav_reset();
        a11y::cues_reset();
        g_said.clear();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Escalator down ahead. Walk onto it.",
                   "escalator direction comes from its actual tile behavior");

        w8(warps + 9 * 8 + 6, 8);
        w8(warps + 9 * 8 + 7, 24);
        set_behavior(2, 0x64); // north arrow
        a11y::nav_reset();
        a11y::cues_reset();
        g_said.clear();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Exit ahead. Leads to Granite Cave, basement level 1. Walk north onto it.",
                   "directional exits describe their approach and basement destination");
    }

    // Background-event elevation. include/global.fieldmap.h: ELEVATION_TRANSITION
    // is 0 and ELEVATION_DEFAULT is 3. GetBackgroundEventAtPosition matches
    // `bgEvent->elevation == playerElevation || == ELEVATION_TRANSITION`, so 0 is
    // the wildcard and 3 is an ordinary elevation. Reading it the other way
    // round - 3 as "any", 0 as "not a wildcard" - made every sign authored at 0
    // (the usual value for a town sign) silent as soon as the player stood at 3
    // or 4.
    {
        reset_guest();
        build_room(0, 0, 1, 10, 10, false);
        set_player(5, 5, 2);
        w8(kObjectEvents + 0x0B, 4);   // the player stands at elevation 4
        const auto events = r32(kMapHeader + 4);
        const auto bg = rom_alloc(12);
        w8(events + 3, 1);
        w32(events + 0x10, bg);
        w16(bg, 5); w16(bg + 2, 4);
        w8(bg + 4, 0); w8(bg + 5, 0);
        w32(bg + 8, 0x08001000);
        a11y::NavState n;
        a11y::read_nav(Mem::current(), &n);
        check(n.lookKind == a11y::LookReadable,
              "a sign at elevation 0 is read from any elevation");
        w8(bg + 4, 4);
        a11y::read_nav(Mem::current(), &n);
        check(n.lookKind == a11y::LookReadable,
              "a sign at the player's own elevation is read");
        w8(bg + 4, 3);
        a11y::read_nav(Mem::current(), &n);
        check(n.lookKind == a11y::LookNone,
              "a sign at another real elevation is not read");
    }

    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(0, 0, 1, 10, 10, false);
        set_player(5, 5, 2);
        const auto object = kObjectEvents + 0x24;
        w8(object, 1);
        w8(object + 5, 7); // boy
        w8(object + 9, 0); w8(object + 10, 0);
        w16(object + 0x10, 12); w16(object + 0x12, 11);
        a11y::NavState n;
        a11y::read_nav(Mem::current(), &n);
        check(n.lookKind == a11y::LookPerson,
              "a non-trainer person directly ahead is not an object");
        w8(object + 1, 0x40);
        a11y::read_nav(Mem::current(), &n);
        check(n.lookKind == a11y::LookNone, "off-screen objects are not announced");
        w8(object + 1, 0);
        w8(object + 5, 60); // berry tree
        const auto s = field_scene();
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Berry tree ahead. Press A.",
                   "berry tree is named when facing it");
        check(cued("berry_tree"), "faced berry tree emits its own cue");
        a11y::nav_reset();
        a11y::cues_reset();
        g_assets.clear();
        g_said.clear();
        set_player(5, 5, 4);
        for (int i = 0; i < 30; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Berry tree north. Press A.",
                   "adjacent berry tree is described even when not faced");
        check(cued("berry_tree"), "adjacent berry tree emits its own cue");
    }

    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(1, 0, kMapTypeIndoor, 5, 5, false);
        set_player(2, 2, 2);
        const auto s = field_scene();
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        check_said(true, "Littleroot Town Brendans House, floor 1.",
                   "entering a named floor includes the floor number");
        set_map_id(1, 1);
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        set_map_id(0, 2);
        for (int i = 0; i < 130; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "New area. Mauville City.",
                   "latest map change is announced after the cooldown");
        check_said(false, "New area. Littleroot Town Brendans House, floor 2.",
                   "pending announcement of a map already left is discarded");
    }

    // ── 0. Sprite kinds ──────────────────────────────────────────────────
    // Pokemon Access names every field sprite (sprites.lua); the ids here are
    // the decomp's OBJ_EVENT_GFX_* order, so a person is named by who they
    // are instead of "Person". Unknown ids must stay nameless rather than
    // guess, which is what the callers fall back from.
    check(std::strcmp(a11y::sprite_spoken(7), "Boy") == 0, "sprite 7 is a boy");
    check(std::strcmp(a11y::sprite_spoken(58), "Nurse") == 0, "sprite 58 is a nurse");
    check(std::strcmp(a11y::sprite_spoken(11), "Little girl") != 0,
          "sprite 11 is not a little girl");
    check(std::strcmp(a11y::sprite_spoken(12), "Little girl") == 0,
          "sprite 12 is a little girl");
    check(a11y::sprite_spoken(0) == nullptr, "the player's own graphics are unnamed");
    check(a11y::sprite_spoken(59) == nullptr, "the item ball stays an item, not a person");
    check(a11y::sprite_spoken(255) == nullptr, "an unknown id is unnamed");
    check(a11y::sprite_table_size() > 40, "the kind table covers the common sprites");

    // ── 0b. The exits line ───────────────────────────────────────────────
    // Pokemon Access lists every warp on the map; ours names only the nearest
    // one while walking. This is the listing, nearest first and de-duplicated
    // by direction, so "Exits north 2, east 4." is what a new room says.
    {
        a11y::NavState ns;
        ns.ok = true;
        ns.x = 10 + 7;   // warp events are plain map tiles, the player is +7
        ns.y = 20 + 7;
        ns.warpCount = 3;
        ns.warps[0].x = 10; ns.warps[0].y = 18;   // north 2
        ns.warps[1].x = 14; ns.warps[1].y = 20;   // east 4
        ns.warps[2].x = 10; ns.warps[2].y = 8;    // north 12: same wall
        const std::string line = a11y::nav_exits_line(ns);
        check(line.find("Exits north 2") != std::string::npos, "nearest exit listed first");
        check(line.find("east 4") != std::string::npos, "a second direction is listed");
        check(line.find("north 12") == std::string::npos,
              "a second door on the same wall is not repeated");
        a11y::NavState none;
        check(a11y::nav_exits_line(none).empty(), "a map with no warps adds nothing");
    }

    // ── 1. The opening room is named ─────────────────────────────────────
    // The session's first map is InsideOfTruck (group 25, num 40 in the pinned
    // decomp's map_groups.json); before this fix the first map was skipped
    // outright unless it was Shoal Cave, so the truck was never named.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(25, 40, kMapTypeIndoor, 3, 3, false);
        set_player(1, 1, 2);
        const auto s = field_scene();
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        check_said(true, "Inside of Truck", "first map (the truck) is named");
        // The same announcement must reach the sound sink, not only the voice:
        // the cue layer is what plays the .ogg on a device.
        bool cued = false;
        for (const std::string& a : g_assets)
            if (a == "map") cued = true;
        check(cued, "map announcement emits the map cue asset");
    }

    // ── 1a. An adjacent object is announced again after walking away ─────
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(0, 0, 1, 20, 10, false);
        set_player(5, 5, 2);
        const auto s = field_scene();
        a11y::nav_frame(s, Mem::current());
        for (int i = 0; i < 20; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }

        const std::uint32_t npc = kObjectEvents + 0x24;
        w8(npc + 0x00, 1);          // active
        w8(npc + 0x05, 7);          // ordinary person
        w8(npc + 0x09, 0);          // map number
        w8(npc + 0x0A, 0);          // map group
        w16(npc + 0x10, 15);        // map tile (8,5) + MAP_OFFSET
        w16(npc + 0x12, 12);
        set_player(7, 5, 2);        // one tile west, facing away
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        auto npc_cues = [] {
            int n = 0;
            for (const std::string& asset : g_assets)
                if (asset == "npc") ++n;
            return n;
        };
        check(npc_cues() == 1, "an adjacent person is announced");

        set_player(3, 5, 2);
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        for (int i = 0; i < 250; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        set_player(7, 5, 2);
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        check(npc_cues() == 2, "the same person is announced after re-approach");
    }

    // ── 2. A map line dropped by the cooldown is retried until it sounds ─
    // The MapTransition cooldown is 90 frames (emerald_cues.cpp). Occupy it
    // with a cue of the same class, then walk into Mauville: the room line is
    // refused at once, and only a retry longer than 90 frames can deliver it.
    // This is the door-onto-a-warp case - two map loads inside one cooldown -
    // and the old 30-frame retry gave up while the cue was still blocked.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        const auto s = field_scene();
        check(a11y::cue_cooldown_frames(a11y::Cue::MapTransition) == 90,
              "MapTransition cooldown is still 90 frames");
        check(a11y::play_cue(a11y::Cue::MapTransition, nullptr),
              "priming cue sounds (the cooldown starts here)");
        a11y::cues_frame();

        build_room(0, 0, 1, 5, 5, false);   // Petalburg City: first map
        set_player(2, 2, 2);
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();

        build_room(0, 2, 1, 5, 5, false);   // Mauville City, one frame later
        set_map_id(0, 2);
        for (int i = 0; i < 130; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "New area. Mauville City",
                   "map line retried past the 90-frame cooldown");
    }

    // ── 2a. A trainer's sight cue survives the global gap ────────────────
    // play_cue() refuses a cue inside the 12-frame global gap, and this layer
    // used to record the sighting as announced before checking that return: a
    // trainer who saw the player a fraction of a second after a door or a map
    // line was silent for the whole approach, which is the one warning before
    // the battle. The engine keeps gTrainerApproachedPlayer latched while the
    // approach script runs, so the retry is frame-by-frame.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        const auto s = field_scene();
        build_room(0, 0, 1, 5, 5, false);
        set_player(2, 2, 2);
        const auto trainer_cues = [] {
            int n = 0;
            for (const std::string& a : g_assets)
                if (a == "trainer") ++n;
            return n;
        };
        check(a11y::play_cue(a11y::Cue::MapTransition, nullptr),
              "the map cue that fills the gap sounds");
        a11y::cues_frame();
        w8(emerald::guest::addr::gTrainerApproachedPlayer, 1);
        a11y::nav_frame(s, Mem::current());
        check(trainer_cues() == 0,
              "a sight cue the rate limiter refused is not recorded as heard");
        for (int f = 0; f < 40 && trainer_cues() == 0; ++f) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check(trainer_cues() == 1, "the sight cue is retried and sounds once");
        for (int f = 0; f < 200; ++f) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check(trainer_cues() == 1, "the sight cue does not repeat afterwards");
    }

    // ── 2b. A malformed coord-event table must not invent a trigger ──────
    // A pointer above 0x08000000 can still be outside the loaded ROM. The old
    // read accepted it and decoded zeroed memory as an event at (0,0), which
    // marked the room as a puzzle and pointed the plate line at nothing.
    {
        reset_guest();
        a11y::puzzle_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, true);
        set_player(5, 5, 2);
        check(!a11y::map_tile_open(Mem::current(), -1, 5),
              "an undefined tile beyond the map is not open");
        const std::uint32_t events = r32(kMapHeader + 0x04);
        w8(events + 2, 8);                 // coordEventCount
        w32(events + 0x0C, 0x09000000u);   // outside the test ROM
        a11y::PuzzleState p;
        check(a11y::read_puzzle(Mem::current(), &p), "malformed trigger room reads");
        check(p.coordEventCount == 0, "an out-of-ROM trigger table yields no triggers");
        check(p.triggerDist == -1, "an out-of-ROM trigger table yields no phantom plate");
    }

    // ── 2c. Out-of-ROM warp and connection tables must not invent exits ──
    // Both tables were accepted on "above 0x08000000" alone. A table outside
    // the loaded ROM therefore decoded as zeros: a door and a road at (0,0),
    // with the door chosen as the nearest exit when the player stood there.
    {
        reset_guest();
        a11y::nav_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, false);
        set_player(7, 7, 2);   // map tile (0,0)
        const std::uint32_t events = r32(kMapHeader + 0x04);
        w8(events + 1, 4);                  // warpCount
        w32(events + 0x08, 0x09000000u);    // warps: outside the test ROM
        const std::uint32_t table = rom_alloc(8);
        w32(table, 1);                      // one connection
        w32(table + 4, 0x09000000u);        // entries: outside the test ROM
        w32(kMapHeader + 0x0C, table);
        a11y::NavState n;
        check(a11y::read_nav(Mem::current(), &n), "malformed exit-table map reads");
        check(n.warpCount == 0 && n.connCount == 0 && n.nearestWarp < 0,
              "out-of-ROM warp/connection tables yield no exits");
    }

    // ── 3. A ledge outdoors does not turn a route into a puzzle room ─────
    // Route 104 shape: outdoor map, a north-facing ledge one step north of the
    // player, and a story trigger two steps north. The ledge line is expected
    // (it is a real affordance); the plate line is not.
    {
        reset_guest();
        a11y::puzzle_reset();
        build_room(3, 10, 1, 10, 10, true);
        set_tile(5, 4, 600);
        set_behavior(600, kMbJumpNorth);
        set_player(5, 5, 2);   // facing north, at the ledge
        const auto s = field_scene();
        for (int i = 0; i < 40; ++i) {
            a11y::puzzle_frame(s, Mem::current(), 0xFFFF);
            a11y::cues_frame();
        }
        check_said(true, "Ledge one step north", "outdoor ledge is still announced");
        check_said(false, "Step plate", "outdoor trigger is not announced as a plate");

        a11y::PuzzleState p;
        check(a11y::read_puzzle(Mem::current(), &p), "outdoor room reads");
        check(!p.indoor, "outdoor room is not indoor");
        check(!p.puzzleMap, "outdoor route is not flagged as a puzzle map");
    }

    // ── 4. The same room indoors keeps its plate guidance ────────────────
    {
        reset_guest();
        a11y::puzzle_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, true);   // a gym-shaped room
        set_tile(5, 4, 600);
        set_behavior(600, kMbJumpNorth);
        set_player(5, 5, 2);
        const auto s = field_scene();
        for (int i = 0; i < 40; ++i) {
            a11y::puzzle_frame(s, Mem::current(), 0xFFFF);
            a11y::cues_frame();
        }
        check_said(true, "Step plate two steps north", "indoor plate is announced");

        a11y::PuzzleState p;
        check(a11y::read_puzzle(Mem::current(), &p), "indoor room reads");
        check(p.indoor, "gym room is indoor");
        check(p.puzzleMap, "indoor trigger tile makes it a puzzle map");
    }

    // ── 5. The layers never write guest memory, and cost is bounded ──────
    {
        reset_guest();
        a11y::puzzle_reset();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 1, kMapTypeIndoor, 12, 12, true);
        set_tile(5, 4, 600);
        set_behavior(600, kMbJumpNorth);
        set_player(5, 5, 2);
        const auto s = field_scene();
        const std::uint64_t before = hash_memory();
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 300; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::puzzle_frame(s, Mem::current(), 0xFFFF);
            a11y::cues_frame();
        }
        const auto t1 = std::chrono::steady_clock::now();
        check(before == hash_memory(), "300 frames leave EWRAM/IWRAM/ROM untouched");
        const double us_per_frame =
            std::chrono::duration<double, std::micro>(t1 - t0).count() / 300.0;
        std::printf("info: nav+puzzle+talk cost %.2f us/frame (300 frames)\n",
                    us_per_frame);
        // Two orders of magnitude under a 16.7 ms frame: this layer cannot be
        // what makes input feel late. The bound is deliberately loose so a slow
        // CI host cannot fail it.
        check(us_per_frame < 1000.0, "per-frame cost stays far below one frame");
    }

    // ── 6. Dialogue silences the field layer ─────────────────────────────
    {
        reset_guest();
        a11y::puzzle_reset();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, true);
        set_player(5, 5, 2);
        w8(kMessageBoxMode, 1);
        g_said.clear();
        const auto s = field_scene();
        for (int i = 0; i < 20; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::puzzle_frame(s, Mem::current(), 0xFFFF);
            a11y::cues_frame();
        }
        check(g_said.empty(), "nothing is spoken while a message box is open");
    }

    // ── 7. A same-elevation ladder is stairs, a door beside one is not ───
    // Warp elevation is the tile's required elevation, not "this is stairs".
    // Cave ladders sit at elevation 3, the same as the floor, and used to be
    // announced as doors. Standing on a stair (elevation 4) used to make the
    // door beside it sound like stairs.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 4, kMapTypeIndoor, 10, 10, false);   // Pokémon Center 1F
        set_tile(5, 4, 600);
        set_behavior(600, 0x61);   // MB_LADDER
        const TestWarp ladder[] = {{5, 4, 3, 0, 0, 0}};
        set_warps(ladder, 1);
        set_player(5, 5, 2);       // facing the ladder
        set_elevation(3);
        const auto s = field_scene();
        // The map line occupies the global gap on the first frame, so the facing
        // line lands a moment later, exactly as it does in play. A ladder keeps
        // its own word and cue; what matters is that it is a floor change and
        // not a door.
        for (int i = 0; i < 40 && !said_contains("Ladder ahead"); ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Ladder ahead", "a same-elevation ladder is stairs");
        check_said(false, "Door", "a ladder is not called a door");
        a11y::NavState n;
        check(a11y::read_nav(Mem::current(), &n) && n.lookKind == a11y::LookStairs,
              "a ladder with no floor token has no invented direction");
    }
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 4, kMapTypeIndoor, 10, 10, false);
        set_tile(5, 4, 601);
        set_behavior(601, 0x65);   // MB_SOUTH_ARROW_WARP, the exit mat
        const TestWarp door[] = {{5, 4, 3, 0, 0, 0}};   // out to Petalburg City
        set_warps(door, 1);
        set_player(5, 5, 2);
        set_elevation(4);          // standing on a stair, door is elevation 3
        const auto s = field_scene();
        // The map line occupies the global gap; the sentence is retried. This
        // exit is an arrow mat, so it is described as an Exit; the point of the
        // case is that the stair beside it does not turn it into stairs.
        for (int i = 0; i < 40 && !said_contains("Exit ahead"); ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Exit ahead", "a door beside a stair is still a door");
        check_said(false, "Stairs", "elevation mismatch does not invent stairs");
    }
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(13, 16, kMapTypeIndoor, 10, 10, false);   // Department Store 1F
        set_tile(5, 4, 602);
        set_behavior(602, 0x60);   // MB_NON_ANIMATED_DOOR, the escalator tile
        const TestWarp up[] = {{5, 4, 0, 0, 17, 13}};  // 2F
        set_warps(up, 1);
        set_player(5, 5, 2);
        set_elevation(3);
        const auto s = field_scene();
        for (int i = 0; i < 40 && !said_contains("Escalator up ahead"); ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Escalator up ahead",
                   "a door metatile onto another floor is stairs up");
    }

    // ── 8. A warp past the eighth is still a door ────────────────────────
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 1, kMapTypeIndoor, 12, 12, false);
        TestWarp many[9];
        for (int i = 0; i < 8; ++i)
            many[i] = TestWarp{0, i, 3, i, 0, 0};
        many[8] = TestWarp{5, 4, 3, 8, 0, 0};   // the one the player is facing
        set_warps(many, 9);
        set_player(5, 5, 2);
        set_elevation(3);
        a11y::NavState n;
        check(a11y::read_nav(Mem::current(), &n), "a nine-warp room reads");
        check(n.warpCount == 9, "the ninth warp is kept");
        check(n.lookKind == a11y::LookDoor, "the ninth warp is the door in front");
    }

    // ── 9. The look probe uses the same object flags as the rest ─────────
    // flags1 0x10 is inanimate (a PC, a machine), not invisible. The look loop
    // used 0x30 and skipped those, and it kept off-screen objects (0x40).
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, false);
        set_player(5, 5, 2);   // facing north, look tile (5,4)
        const std::uint32_t npc = kObjectEvents + 0x24;
        w8(npc + 0x00, 1);
        w8(npc + 0x01, 0x10);   // inanimate
        w8(npc + 0x05, 1);
        w8(npc + 0x09, 1);
        w8(npc + 0x0A, 8);
        w16(npc + 0x10, 5 + 7);
        w16(npc + 0x12, 4 + 7);
        const auto s = field_scene();
        for (int i = 0; i < 40 && !said_contains("Object here"); ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check_said(true, "Object here", "an inanimate object in front is announced");

        g_said.clear();
        w8(npc + 0x01, 0x40);   // off-screen
        a11y::nav_reset();
        a11y::cues_reset();
        a11y::nav_frame(s, Mem::current());
        a11y::cues_frame();
        check_said(false, "Object here", "an off-screen object is not announced");
    }

    // ── 10. Landmark sounds keep playing; the sentence does not ──────────
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 4, kMapTypeIndoor, 10, 10, false);
        set_tile(5, 3, 603);
        set_behavior(603, 0x65);
        const TestWarp door[] = {{5, 3, 3, 0, 0, 0}};
        set_warps(door, 1);
        set_player(5, 5, 1);   // facing south, door two tiles north
        set_elevation(3);
        const auto s = field_scene();
        for (int i = 0; i < 90; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        // This exit is an arrow mat, so it is described as an Exit; what is
        // being pinned is that standing next to it does not repeat the sentence.
        check(said_count("two steps north") == 1,
              "an exit mat is spoken once while you stand by it");
        check(asset_count("door") >= 3, "the door sound keeps playing while in range");
    }
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(0, 0, 1, 10, 10, false);
        set_player(5, 5, 1);   // facing away from the person
        const std::uint32_t npc = kObjectEvents + 0x24;
        w8(npc + 0x00, 1);
        w8(npc + 0x05, 4);   // graphics 4: a person sprite (0..3 are the player)
        w8(npc + 0x09, 0);
        w8(npc + 0x0A, 0);
        w16(npc + 0x10, 6 + 7);   // one tile east
        w16(npc + 0x12, 5 + 7);
        const auto s = field_scene();
        for (int i = 0; i < 90; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        // Graphics 4 is OBJ_EVENT_GFX_QUINTY_PLUMP: the sprite table names
        // the kind, so the line says who the person is rather than "Person".
        check(said_count("Plump man") == 1, "a person is spoken once, by sprite kind");
        check(asset_count("npc") >= 3, "the person sound keeps playing while adjacent");
    }
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 1, kMapTypeIndoor, 10, 10, false);
        set_sign(5, 4);
        set_player(5, 5, 2);
        const auto s = field_scene();
        for (int i = 0; i < 90; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        check(said_count("Something to read") == 1, "a sign is spoken once");
        check(asset_count("sign") >= 3, "the sign sound keeps playing while faced");
    }

    // ── 10c. Two landmarks share one pulse window ────────────────────────
    // Each cue used to pulse on its own 30-frame clock, so a door two tiles
    // away and a person beside the player were two loops on two phases: 11
    // sounds in two seconds (measured on this fixture before the fix), which is
    // what "everything pulses" sounds like. One landmark pulses per window now.
    {
        reset_guest();
        a11y::nav_reset();
        a11y::cues_reset();
        build_room(8, 4, kMapTypeIndoor, 10, 10, false);
        set_tile(5, 3, 606);
        set_behavior(606, 0x65);
        const TestWarp door[] = {{5, 3, 3, 0, 0, 0}};
        set_warps(door, 1);
        set_player(5, 5, 2);      // facing away from both: two nearby landmarks
        set_elevation(3);
        const std::uint32_t npc = kObjectEvents + 0x24;
        w8(npc + 0x00, 1);
        w8(npc + 0x05, 4);        // a person sprite
        w8(npc + 0x09, 4);
        w8(npc + 0x0A, 8);
        w16(npc + 0x10, 6 + 7);   // one tile east
        w16(npc + 0x12, 5 + 7);
        const auto s = field_scene();
        for (int i = 0; i < 120; ++i) {
            a11y::nav_frame(s, Mem::current());
            a11y::cues_frame();
        }
        const int door_n = asset_count("door");
        const int npc_n = asset_count("npc");
        // Two sentences and at most four shared pulses in two seconds.
        check(door_n + npc_n <= 8, "two landmarks share one pulse window");
        // ...and neither is starved by the other, which is why the window goes
        // to the landmark that has waited longest instead of the first asked.
        check(door_n >= 2 && npc_n >= 2, "neither landmark is starved");
    }

    // ── 11. A stair step pings, and a door cue cannot swallow it ──────────
    {
        reset_guest();
        a11y::nav_reset();
        a11y::puzzle_reset();
        a11y::cues_reset();
        build_room(8, 4, kMapTypeIndoor, 10, 10, false);
        set_tile(5, 4, 604);
        set_behavior(604, 0x61);
        set_player(5, 5, 2);
        set_elevation(3);
        const auto s = field_scene();
        a11y::puzzle_frame(s, Mem::current(), 0xFFFF);   // establish the tile
        check(a11y::play_cue(a11y::Cue::Door, nullptr), "a door cue occupies the gap");
        a11y::cues_frame();
        set_player(5, 4, 2);
        set_elevation(3);
        a11y::puzzle_frame(s, Mem::current(), 0xFFFF);
        check(asset_count("stairs_ping") >= 1,
              "stepping onto stairs pings even inside the global gap");
    }

    if (g_fails == 0)
        std::printf("nav_puzzle_test: %d checks passed\n", g_checks);
    else
        std::printf("nav_puzzle_test: %d of %d checks FAILED\n", g_fails, g_checks);
    return g_fails == 0 ? 0 : 1;
}
