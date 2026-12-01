// emerald_sprites.cpp — graphics id to spoken kind.
//
// The mapping is the decomp's own `OBJ_EVENT_GFX_*` numbering (pinned revision,
// include/constants/event_objects.h). Only the wording is chosen here, for
// speech: short, unambiguous, and readable by a screen reader without spelling
// tricks. Variants that differ only in appearance ("Boy 1", "Boy 2", "Boy 3")
// share one word, because a blind player has no use for which sprite sheet the
// game picked; kinds that differ in who they are (nurse, sailor, bug catcher)
// get their own.
//
// Deliberately not named: the player's own graphics (0-3), scenery and props
// (boulders, rocks, trees, the moving box), and anything past this table. The
// caller falls back to "Person" there, which is still true.

#include "emerald_sprites.h"

namespace emerald::accessibility {
namespace {

struct SpriteName {
    int graphics;
    const char* spoken;
};

// Indexed by graphics id, ascending. `sprite_spoken` binary-searches it so a
// typo or a gap shows up as a null rather than a wrong name.
constexpr SpriteName kSprites[] = {
    {4, "Plump man"},        // OBJ_EVENT_GFX_QUINTY_PLUMP
    {5, "Ninja boy"},
    {6, "Twin"},
    {7, "Boy"},
    {8, "Girl"},
    {9, "Boy"},
    {10, "Girl"},
    {11, "Little boy"},
    {12, "Little girl"},
    {13, "Boy"},
    {14, "Girl"},
    {15, "Rich boy"},
    {16, "Woman"},
    {17, "Fat man"},
    {18, "Pokéfan"},
    {19, "Man"},
    {20, "Woman"},
    {21, "Expert"},
    {22, "Expert"},
    {23, "Man"},
    {24, "Woman"},
    {25, "Pokéfan"},
    {26, "Woman"},
    {27, "Cook"},
    {28, "Receptionist"},
    {29, "Old man"},
    {30, "Old woman"},
    {31, "Camper"},
    {32, "Picnicker"},
    {33, "Man"},
    {34, "Woman"},
    {35, "Youngster"},
    {36, "Bug catcher"},
    {37, "Psychic"},
    {38, "School kid"},
    {39, "Maniac"},
    {40, "Hex maniac"},
    // 41 is Rayquaza, static scenery.
    {42, "Swimmer"},
    {43, "Swimmer"},
    {44, "Black belt"},
    {45, "Beauty"},
    {46, "Scientist"},
    {47, "Lass"},
    {48, "Gentleman"},
    {49, "Sailor"},
    {50, "Fisherman"},
    {51, "Triathlete"},
    {52, "Triathlete"},
    {53, "Tuber"},
    {54, "Tuber"},
    {55, "Hiker"},
    {56, "Triathlete"},
    {57, "Triathlete"},
    {58, "Nurse"},
    // 59 is the item ball: the nav layer already calls that an item.
};

constexpr int kCount = static_cast<int>(sizeof(kSprites) / sizeof(kSprites[0]));

}  // namespace

int sprite_table_size() { return kCount; }

const char* sprite_spoken(int graphics) {
    int lo = 0, hi = kCount - 1;
    while (lo <= hi) {
        const int mid = lo + (hi - lo) / 2;
        if (kSprites[mid].graphics == graphics) return kSprites[mid].spoken;
        if (kSprites[mid].graphics < graphics) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return nullptr;
}

}  // namespace emerald::accessibility
