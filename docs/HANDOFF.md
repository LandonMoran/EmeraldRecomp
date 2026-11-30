# Handoff: EmeraldRecomp spoken interface (Android + playtest)

> **Read this first if you are taking over.** It is self-contained: branch,
> current build, what is proven, what is not, the exact commands, and the rules
> this project works under. Then read [CLAUDE.md](../CLAUDE.md) (the platform
> execution contract) and [ACCESSIBILITY.md](ACCESSIBILITY.md) (the spoken
> interface reference).

Last updated: **2026-11-30**. Everything here describes branch
`feature/puzzle-playtest`; run `git log --oneline -5` for the documentation
commits that follow the Android build commit named above.

## At a glance

| Item | Value |
| --- | --- |
| Repository | `LandonMoran/EmeraldRecomp` (public fork of `mstan/EmeraldRecomp`) |
| Working branch | **`feature/puzzle-playtest`** — all accessibility work is here, not on `main` |
| Android build commit | `0ddf4d3` — *Ignore a stale text-to-speech engine after a voice change* (this handoff's documentation commits sit on top of it) |
| Open PR | #2 (`feature/puzzle-playtest` → `main`) |
| `origin/main` | `0f6faba`; `main` does **not** contain the accessibility commits |
| Android CI | **run #10 (`46329627854`) succeeded** on `0ddf4d3` (2026-11-30T01:02:56Z) |
| APK artifact | `emeraldrecomp-debug-apk`, id **`15338317760`**, 143,335,014 bytes (zip) |
| Gradle log artifact | `gradle-log`, id `15338263101` |
| Unit tests | **7/7 `emerald_*` tests pass** on this commit (`ctest --test-dir build -R '^emerald_'`) |
| Engine dependency | sibling `gbarecomp` checkout (submodule), live `main` |
| ROM | never in the repo; Emerald USA, SHA-1 `f3ae088181bf583e55daf962a92bb46f4f1d07b7` |

The Android APK has **not been run on a device** in this workspace. Everything
below marked *compile-checked* was compiled, not played.

## What this project is

A static recompilation of Pokémon Emerald (GBA) built on `gbarecomp`, plus a
game-specific **spoken interface** for blind players:

* every string the game prints is captured at the `AddTextPrinter` entry point
  and spoken before the typewriter animation;
* menus, lists, the bag, the PC, battles, the naming screen, overworld
  navigation, terrain and puzzles are read from guest memory (read-only) and
  spoken;
* the game is steered only through the same synthesized key presses the touch
  layer uses — the spoken layer never writes guest memory or calls guest code;
* Android speech is the app's own `TextToSpeech`, not a TalkBack node tree over
  the game (a node tree made the game unplayable with a controller).

The top-level rules are in [CLAUDE.md](../CLAUDE.md). The ones that matter most:

1. **The decomp is reference only** (`pret/pokeemerald` symbol names/addresses);
   its C source never enters this repo.
2. **mGBA is the oracle.** Do not blame the engine or ROM without proof.
3. **No fabricated PASS rows.** Every audit claim quotes the spoken line and
   names the transcript; docs without evidence are wrong docs.
4. **Puzzles are solved pad-only.** Dev hooks are only for setup (`force_map`,
   puzzle vars, flags, party repair); no HP/SaveBlock writes.
5. **Generated C is never edited** (`variants/emerald/generated/` is rebuilt).
6. Commits end with `🤖 Generated with Codebuff` /
   `Co-Authored-By: Codebuff <noreply@codebuff.com>`.

## What changed on 2026-11-30 (this pass)

Four player-reported Android problems were addressed on
`feature/puzzle-playtest`:

| Commit | Change |
| --- | --- |
| `0fdfbff` | **Voice engine choice.** New `VoiceSettings.java`; the launcher's Spoken interface card gains a **Voice engine** row that cycles installed engines (and "System default"). The choice is stored in app preferences (`emerald_voice`), not `mods/state.toml`, and is used by both the launcher's `SetupVoice` and the game's `EmeraldAccessibility`, with fallback to the system default if the engine disappears. |
| `0fdfbff` | **Read whole screen.** The read command (L) now reads *every* entry of a menu, list or bag (`menu_all_speech`, `list_all_speech`, `bag_all_speech` in `emerald_a11y.cpp`), not just the highlighted row. The launcher also narrates all of its text, not only status lines and buttons. |
| `0fdfbff` | **Launcher reachability.** `EmeraldSetupActivity` clears the engine's `skip_launcher_on_boot` preference before the engine reads it, so opening the app lands on the setup/settings screen; the engine's skip checkbox is hidden because the spoken settings only exist there. |
| `0fdfbff` | **Controller on the launcher.** `dispatchKeyEvent` maps a gamepad's `KEYCODE_BUTTON_A`/`BUTTON_1` to `performClick()` on the focused control (Android does not do this itself); the game view is no longer made non-focusable (`setFocusable(false)` removed) because that routed pad input inconsistently. |
| `0ddf4d3` | **Engine-restart race.** `SetupVoice` uses a generation counter so a previous engine finishing `onInit` after the player picks another engine cannot mark the new one ready. |

Compile checks performed in this workspace (not device tests):

* `emerald_a11y.cpp` builds with the project's configured Ninja target.
* All seven `emerald_*` unit tests pass: extended view, hotkeys, settings, HP
  readout, terrain, Trick House tables, state slots.
* All spoken-Android Java files compile with `javac 17` against the Robolectric
  `android-all` jar, together with the engine's `GbaSetupActivity`,
  `GbaGameActivity`, `GbaGameConfig`, `GbaNative`, `NativeSaveStore` and a
  one-class `org.libsdl.app.SDLActivity` stub (see commands below).

## Current playability state

The authoritative list is [PLAYABILITY_AUDIT.md](PLAYABILITY_AUDIT.md); this is
the short form.

**Proven (evidence in `artifacts/playtest/reports/`):** the ordinary loop —
dialogue, signs, NPCs, doors and map names, adjacency, trainer sight, battles
(HP, moves, items, EXP), bag contents, shops, healing, saving, options, all
eight Hoenn gyms, ledges/pits/ice/statues/warp panels, catching and party
readback, cut trees, Strength boulders, Rock Smash rocks (13 of 14 maps), Shoal
Cave tides, Sootopolis ice gates, Mossdeep statue route (closed 2026-11-29).

**Open / partial:**

| Item | Status |
| --- | --- |
| Trick House rooms 6 and 7 | **Not solved.** Rooms 1, 2, 3, 4, 5 and 8 are solved on the pad with `VAR_TRICK_HOUSE_PUZZLE_N_STATE` 0→1. Room 6 (rotating gates) and room 7 (arrow tiles/colour buttons + one-way warps) now have full cues (`emerald_trick_house.{h,cpp}`, commit `95fe0bf`), but the solver work was abandoned after repeated bookkeeping failures. The user explicitly deprioritised resuming it; do not restart unless asked. |
| Android voice/launcher/controller changes | **Compile-checked only.** Needs a device pass (checklist below). |
| Victory Road B1F breakable rock | Not walked (out of scope in the earlier session); every other Rock Smash map covered. |
| Route knowledge between towns | Nothing describes which exit leads where; travel is exploration (known gap, not a bug). |
| Cross-gym layout description | The read key describes one tile; there is no "describe the whole room" layout line (open audit item). |

Historical room-by-room detail is in [PUZZLE_PLAYTEST.md](PUZZLE_PLAYTEST.md).
That file is a chronological log: **later sections supersede earlier attempts**
(it now carries a status banner; the room table was refreshed on 2026-11-30).

## Repository map for this work

| Path | Role |
| --- | --- |
| `src/accessibility/emerald_a11y.{h,cpp}` | Core spoken layer: text capture, menus/lists/bag/battle/naming/PC, scene speech, read/repeat/stop, save-state sheet, TCP commands |
| `src/accessibility/emerald_a11y_android.cpp` | JNI bridge: native → `EmeraldAccessibility` (speak/stop/rate), audio-cue sink, slot hotkey |
| `src/accessibility/emerald_hotkeys.h` | Pad chord decoder (read/repeat/stop + optional save/load/slot commands) |
| `src/accessibility/emerald_settings.h` | Option values parsed from `mods/state.toml` |
| `src/accessibility/emerald_nav.cpp`, `emerald_terrain.cpp`, `emerald_puzzle.cpp` | Overworld exits/adjacency, terrain, puzzle cues (incl. Trick House) |
| `src/accessibility/emerald_cues.{h,cpp}`, `emerald_text_filter.*`, `emerald_state_slots.h`, `emerald_map_names.*` | Audio cues, HP readout filter, save-state file paths, map names |
| `android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/` | `EmeraldAccessibility` (game voice), `SetupVoice` (launcher voice), `EmeraldSetupActivity` (spoken launcher + settings card), `VoiceSettings` (**new**: engine choice), `SpokenUiSettings` (TOML editor), `A11yCues` (SoundPool) |
| `src/mods/emerald_accessibility_plugin.cpp` | Mod activation: reads options, enables the layer, greeting |
| `mods/preloaded/packages/pokemon-emerald.accessibility.spoken-ui/1.0.0/manifest.toml` | The shipped mod + option definitions |
| `gbarecomp/` | Engine submodule (runtime, recompiler, Android shell, SDL); do not edit generated C |
| `artifacts/playtest/` | Harness + 119 report files; `README.md` indexes what each transcript proves |
| `docs/` | Accessibility reference, controls, audit, puzzle log, playtest harness, Android CI |

## Build and verify

### Native (this VM has a configured `build/`)

```sh
# from the repo root; cmake/ninja live in the tool venv
export PATH="$PWD/.toolvenv/bin:$PATH"

# one accessibility translation unit (fast check)
ninja -C build CMakeFiles/EmeraldRecomp.dir/src/accessibility/emerald_a11y.cpp.o

# full game
ninja -C build EmeraldRecomp

# a11y unit tests (settings, hotkeys, terrain, trick-house tables, HP readout,
# extended view, state slots)
ctest --test-dir build -R emerald
```

Running the game headless (needs a locally supplied ROM/BIOS; both are
gitignored and present in this worktree, not in a fresh clone):

```sh
./build/EmeraldRecomp --bios gbarecomp/bios/bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 \
  --frames 400000000 --save artifacts/playtest/emerald.sav \
  variants/emerald/game.toml
```

The TCP debug port is **19892**; the harness drivers are in
`artifacts/playtest/` (`README.md` explains them). Dev-only tools are compiled
out unless the build enables them (`EMERALD_DEVTOOLS=ON`).

### Java compile check (no Android SDK/Gradle needed)

This VM has **no JDK or Android SDK** by default. The check used here downloads
a JDK and the Robolectric platform jar into `/tmp` (ephemeral; re-download after
a restore):

```sh
mkdir -p /tmp/a11ycheck && cd /tmp/a11ycheck

curl -fsSL -o jdk.tar.gz \
  "https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.12%2B7/OpenJDK17U-jdk_x64_linux_hotspot_17.0.12_7.tar.gz"
tar xzf jdk.tar.gz

curl -fsSL -o android-all.jar \
  "https://repo1.maven.org/maven2/org/robolectric/android-all/13-robolectric-9030017/android-all-13-robolectric-9030017.jar"

mkdir -p stubs/org/libsdl/app
cat > stubs/org/libsdl/app/SDLActivity.java <<'EOF'
package org.libsdl.app;

import android.app.Activity;
import android.os.Bundle;

public class SDLActivity extends Activity {
    protected Thread mSDLThread;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
    }

    public void setOrientationBis(int width, int height, boolean resizable, String hint) {
    }
}
EOF

# $WORKSPACE is this chat's worktree root
./jdk-17.0.12+7/bin/javac -nowarn -cp android-all.jar -d out \
  "$WORKSPACE"/android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/*.java \
  "$WORKSPACE"/gbarecomp/platform/android/java/org/gbarecomp/*.java \
  stubs/org/libsdl/app/SDLActivity.java
```

The stub exists only because the engine's `GbaGameActivity` extends SDL's Java
class; it lets the real `GbaSetupActivity` parent type-check the subclass. The
Gradle build compiles the real SDL project.

### Android APK via GitHub Actions

The workflow is `.github/workflows/android-apk.yml`, **`workflow_dispatch`
only**. It fetches the owner's ROM from the `EMERALD_ROM_SOURCE` secret (never
print that value), recompiles the corpus, builds `:app:assembleDebug`, refuses to
upload an APK containing `*.gba`/`*.sav`/`*.gbs`, and uploads
`emeraldrecomp-debug-apk` + `gradle-log`.

Dispatch it **on `feature/puzzle-playtest`**, not `main`:

```sh
gh workflow run android-apk.yml --ref feature/puzzle-playtest
# or Actions -> Android APK -> Run workflow -> branch feature/puzzle-playtest
```

CI runs are serialised (a second dispatch waits for the first), and a run takes
roughly **17–25 minutes**. Run #10's artifact zip is 143.3 MB; the debug APK
inside is roughly 148 MB (debug builds keep full symbols).

Download/verify in this environment:

* `GITHUB_DOWNLOAD_AN_ARTIFACT` (GitHub integration, owner `LandonMoran`,
  repo `EmeraldRecomp`, artifact id above) — the artifact API needs a signed-in
  session, so a phone's browser can only use the web UI when signed in as the
  owner.
* Unzip, confirm `app-debug.apk`, package `com.mstan.emeraldrecomp`, launcher
  `com.mstan.emeraldrecomp.accessibility.EmeraldSetupActivity`, v2/v3 signing,
  and no `.gba`/`.sav` inside. Debug builds are large and debug-signed.
* The old gofile link from run #8 is stale; do not distribute it.

## Device checklist for the next agent (unverified changes)

Run these on a real Android device with a controller and, separately, TalkBack:

1. Open the app with the ROM already imported → the **launcher appears every
   time**, narrates its whole page, and **Play** starts the game.
2. **Voice engine** row: cycles "System default" and every installed engine with
   an audible name ("Voice engine: <name>, N of M."). Pick the engine the player
   actually uses (the one configured for their screen reader is often *not* the
   system default). Confirm the launcher's own voice changes immediately and the
   game speaks with it after Play.
3. Uninstall/disable a chosen engine, reopen the app → speech falls back to the
   system default instead of going silent.
4. **L on a menu / list / bag** reads *all* entries plus "Selected: …"; moving
   the cursor still reads only the row it lands on.
5. Controller on the launcher: D-pad moves focus (each control is spoken), **A
   activates the focused control**, and no press activates twice.
6. In game with the controller: Start menu navigation, battle menus and list
   scrolling behave one press per press (the `setFocusable(false)` removal is
   the suspected fix for the reported erratic menus).
7. Quit the game → the launcher is reachable; reopening the app always is.

If a voice change is silent, capture `adb logcat -s EmeraldA11y EmeraldSetupVoice`
— both classes log engine failures and fallbacks.

## Known landmines

* **Do not dispatch CI from `main`** or merge the branch until the Android pass
  is done; `main` has none of the accessibility work.
* **ROM/BIOS are never committed.** `variants/emerald/roms/` and the BIOS are
  local; a fresh clone has neither, and the native link fails without the
  recompiled corpus.
* `artifacts/apk/` (built APK + upload scripts) and `artifacts/playtest/p6_*.py`
  (abandoned room-6 solvers) are **untracked**; `artifacts/playtest/trick_house.py`
  has an uncommitted `to_overworld()` helper. They are not part of the build and
  a fresh clone will not have them.
* The Trick House room-2 search log in `PUZZLE_PLAYTEST.md` predates the final
  solve; trust the status banner and the audit, not the older prose.
* The spoken layer must never write guest memory. If a fix seems to need a
  memory write, the design is wrong — read the state and press keys instead.

## Suggested first actions

1. Read `CLAUDE.md`, this file, `docs/ACCESSIBILITY.md`, then the audit's
   *Release readiness* section.
2. Device-test the run #10 APK against the checklist above; fix what fails and
   rebuild via CI.
3. If the user asks for room 6/7: the cue module and arm/rotation tables are in
   `src/accessibility/emerald_trick_house.cpp` and the abandoned solver notes in
   `artifacts/playtest/p6_model.py`; the unresolved blockers are recorded in the
   audit. Do not resume unprompted.
4. Keep docs evidence-backed: every behavioural claim needs a transcript or a
   build/test result behind it.
