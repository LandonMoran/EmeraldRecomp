// emerald_sprites.h — what a person on the field is, from its graphics id.
//
// The layer could already tell a boulder, a rock, a cuttable tree and an item
// ball apart from a person, but every other person read as "Person": a nurse,
// a shop clerk, a sailor and a small child all sounded alike. Pokemon Access
// solves this with its `sprites` table (game/emerald/en/sprites.lua); the ids
// here come from the pinned decomp instead, `OBJ_EVENT_GFX_*` in
// include/constants/event_objects.h, so nothing unlicensed is copied - the
// constant order is the game's, and only the spoken wording is ours.
//
// Ids are stable per game version, which is why they can be a table at all.
// An id with no entry (a fan-made sprite, a version difference) returns null
// and the caller keeps saying "Person" rather than guessing.

#pragma once

namespace emerald::accessibility {

// Spoken name for an object's graphics id ("Boy", "Old man", "Bug catcher"),
// already capitalised for the start of a sentence. Null when the id is not a
// kind worth naming: the player's own sprites, scenery, and anything unknown.
const char* sprite_spoken(int graphics);

// Number of named kinds, for the docs and the test that pins a few of them.
int sprite_table_size();

}  // namespace emerald::accessibility
