// emerald_cues.h — audio cues for the Pokémon Emerald accessibility layer.
//
// Sounds are played OUTSIDE the game through the accessibility layer (Android:
// SoundPool via the JNI bridge; desktop: logged so headless runs surface them).
// Emerald's own audio, menus and save data are never touched.
//
// The mapping from event to asset lives in one table (emerald_cues.cpp,
// kCueTable) so it can be extended without touching detection or navigation
// code: add an enumerator, add a table row, drop the asset next to the others,
// and the player picks it up by name.
//
// Every cue is rate-limited twice: a per-cue cooldown, and a global minimum
// gap so two events in the same moment cannot overlap (shorter between
// footsteps). A higher-priority cue
// may interrupt the gap; everything else waits and is dropped rather than
// queued, so the ears never lag behind the game.

#pragma once

#include <cstdint>

namespace emerald::accessibility {

// Event classes the layer can announce with a sound. Keep the numeric values
// stable: the Android player maps assets by name, but tests and logs use these.
enum class Cue : int {
    Door = 0,           // a door / exit warp is adjacent
    StairsUp,           // stairs that change floor upward
    StairsDown,         // stairs that change floor downward
    MapTransition,      // the map changed (new area)
    Npc,                // a person is adjacent
    Object,             // an interactive object / sign / machine is adjacent
    Item,               // a collectible (item ball) is adjacent
    Target,             // a navigation target was reached
    InteractOk,         // an interaction produced game text
    InteractFail,       // an interaction produced nothing
    // Only events the game itself is silent about get a sound. Menus, cursor
    // moves and the start of a battle already have Emerald's own effects and
    // music, so the layer must not add a second sound on top of them; a sign or
    // a trainer standing in front of you makes no noise at all, which is why
    // these two do.
    Sign,               // a sign, the wall clock, the TV: something to read
    Trainer,            // a trainer, not just a person
    // Footsteps. The game makes no sound when the player walks, so without these
    // there is nothing to count tiles by and no way to hear a surface change.
    // The set mirrors Pokemon Access's s_grass / s_sand / s_water / s_ice cues.
    Step,               // ordinary floor: one step, so movement is audible
    StepGrass,
    StepSand,
    StepWater,
    StepIce,
    StepAsh,
    // A step the game refused: the sound of meeting the edge of the room, which
    // is how a wall is found by ear instead of by being told once.
    Wall,
    Ladder,
    BerryTree,
    // A short ping on a stair tile, and the sound that keeps playing while
    // stairs are in range.
    StepStairs,
    // Terrain that answers back. Pokemon Access carries s_cracked_ice,
    // s_thin_ice, s_hole and the waterfall for these, and a step alone cannot
    // say them: the ground is about to give way, or water is roaring next to
    // you, and both are worth knowing before you commit the next tile.
    IceCrack,           // stepped onto cracked ice
    ThinIce,            // thin ice underfoot: it may break
    Waterfall,          // a waterfall underfoot or in front
    Fall,               // a hole or pit underfoot: the floor gives way
    // Interaction feedback. Pokemon Access plays indicator.wav for a menu step,
    // s_boulder when a boulder is the thing in the way and s_switch when a
    // floor plate answers; separate sounds let these land without a sentence.
    MenuClick,          // the menu cursor moved to another row
    Boulder,            // a pushable boulder is in the way
    Switch,             // a floor plate or switch was pressed
    Count
};

const char* cue_name(Cue cue);

// Asset base name inside the packaged sfx directory (no extension). The Java
// player resolves "<asset>.ogg"; when it is absent it synthesizes a fallback
// tone, so a missing asset degrades instead of failing.
const char* cue_asset(Cue cue);

// Frames (60 Hz) before the same cue may sound again, and its relative
// priority when two cues land in the same frame.
int cue_cooldown_frames(Cue cue);
int cue_priority(Cue cue);

// Platform sink. `asset` is a cue_asset() name, `say` an optional string to
// speak alongside the sound (null when the caller already spoke). When no sink
// is installed, cues are logged as "[emerald:a11y] cue: <name> (<asset>)".
//
// `pan` is stereo position in thousandths: -1000 hard left, 0 centre, +1000
// hard right. Pokemon Access plays its movement sounds that way
// (`audio.play(..., pan, vol)` in gba.lua), which is how a blind player learns
// which side a door or a wall is on without a sentence. A cue with no side of
// its own (a footstep, a map change) passes 0.
using CueFn = void (*)(const char* asset, const char* say, int interrupt, int pan);
void install_cue_sink(CueFn fn);

// Whether a platform sink is attached. The Android bridge uses this to keep
// retrying the cue class when speech attached but the cue player did not (a
// missing class used to leave cues logging for the whole session with no
// second attempt, since the bridge considered itself ready).
bool cue_sink_installed();

// Play a cue. `say` is spoken alongside the sound when the spoken-announcement
// option is on (default on); pass null to keep it silent. `pan` places the
// sound left or right (see CueFn); it is clamped to [-1000, 1000].
// Returns true when the cue actually sounded: a cue dropped by a cooldown
// must not be remembered as announced, or the caller never retries it.
bool play_cue(Cue cue, const char* say = nullptr, int pan = 0);

// Sound only, on a short interval, while a landmark is still what you are next
// to. Speech stays with play_cue (once). A beacon ignores the announcement
// cooldown and the global gap, and it does not set the gap, so a door that
// keeps sounding cannot swallow a step or a sentence. Only one landmark pulses
// at a time (one per half second, oldest wait first), so a room full of things
// cannot turn into a chorus. `force` plays now and restarts the interval — a
// stair step, which has to be heard even if the beacon just pulsed. Returns true
// when a sound was sent by this call; a pulse deferred to the shared window
// returns false and is sent later.
bool play_cue_beacon(Cue cue, bool force = false);

// Interaction outcomes. `note_action` records that the player asked for an
// interaction; the next printed game text confirms it (InteractOk) or the
// deadline expiring means nothing happened (InteractFail).
void note_action(int action);   // emerald::accessibility::Action as int
void note_game_text();
// Tell the cue layer whether the field is occupied (a message box is up, a
// script has the player locked, or a battle is running). An A press while it is
// busy is paging or advancing that scene, not an interaction that produced
// nothing, so it must not arm - or expire - the "nothing happened" deadline.
void note_field_busy(bool busy);
void cues_frame();              // ages the pending expectation; call once per frame
void cues_reset();

// Optional spoken announcements alongside the sounds (the sounds still play).
bool spoken_alongside();
void set_spoken_alongside(bool on);

// Introspection for docs and tests: rows of "name|asset|cooldown|priority".
int cue_table_size();
const char* cue_table_row(int index);

}  // namespace emerald::accessibility
