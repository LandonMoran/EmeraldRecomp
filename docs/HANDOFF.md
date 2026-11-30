# Handoff: EmeraldRecomp spoken interface (Android + playtest)

> **Read this first if you are taking over.** It is self-contained: branch,
> current build, what is proven, what is not, the exact commands, and the rules
> this project works under. Then read [CLAUDE.md](../CLAUDE.md) (the platform
> execution contract) and [ACCESSIBILITY.md](ACCESSIBILITY.md) (the spoken
> interface reference).

Last updated: **2026-11-30**. The accessibility audit was squash-merged into
`main` as `76a51e3` (PR #2). The current edge-case pass is on the local branch
`audit/edge-cases-2026-11-30`, branched from that commit; run `git log
--oneline -5` for the documentation commits.

Cold-start tested on 2026-11-30: the smoke test, native tests, the Java compile
block and the APK verification commands below were executed as written from a
fresh shell. This pass caught and fixed three things a newcomer would have hit:
the BIOS filename, an undefined `$WORKSPACE` in the Java block (the `cd` came
before it), and instructions that assumed `gh`/`adb` exist here.

## Getting the checkout ready

Every command below assumes the repo root. Start here:

```sh
cd "$(git rev-parse --show-toplevel)"
git branch --show-current          # expect audit/edge-cases-2026-11-30, or main
git log --oneline -3
```

`main` now contains the accessibility audit (`76a51e3`). A new chat that starts
on `main` can branch from it directly; do not force a branch another chat has
checked out:

```sh
git fetch origin main
git checkout -b work origin/main
```

Push to the branch the user names. Do not push this local edge-case branch to
`main`.

Tooling in this VM: **no `gh`, no `adb`, no JDK and no Android SDK**;
`cmake`, `ninja` and `ctest` are in `./.toolvenv/bin`. `git submodule status` can
show `-` for `gbarecomp` and `recomp-ui` while their files are present (the
worktree was materialised without submodule metadata). Do **not** re-init or
force-update them unless the directories are actually empty.

## At a glance

| Item | Value |
| --- | --- |
| Repository | `LandonMoran/EmeraldRecomp` (public fork of `mstan/EmeraldRecomp`) |
| Working branch | **`audit/edge-cases-2026-11-30`** — edge-case pass branched from merged `main` (remote branch after this pass) |
| Android build commit | `0ddf4d3` — *Ignore a stale text-to-speech engine after a voice change* (this handoff's documentation commits sit on top of it) |
| Open PR | none; PR #2 (`feature/puzzle-playtest` → `main`) was squash-merged as `76a51e3` |
| `origin/main` | `76a51e3`; `main` contains the accessibility audit |
| Android CI | **run #10 (`46329627854`) succeeded** on `0ddf4d3` (2026-11-30T01:02:56Z) |
| APK artifact | `emeraldrecomp-debug-apk`, id **`15338317760`**, 143,335,014 bytes (zip) |
| Gradle log artifact | `gradle-log`, id `15338263101` |
| Unit tests | **26/26 `emerald_*` test entries pass** (13 programs) in this worktree's configured `build/cmake-check/` (`ctest --test-dir build/cmake-check -R '^emerald_'`); a fresh worktree without the corpus cannot build them |
| Engine dependency | `gbarecomp` submodule pinned at `62b6a94`; the host-audio bridge fix is carried in `patches/gbarecomp-audio-bridge.patch` (see the APK section) until it lands upstream |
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
| this pass | **Puzzle line gated to real puzzle rooms.** The read key treated *any* map with a coord event as a puzzle, so routes, towns and cutscene triggers read as "Puzzle. Plate five steps north." — the puzzle system announcing itself where there is no puzzle. A coord event is a plate only indoors (`MAP_TYPE_INDOOR`), the rule `puzzle_frame` already used; `PuzzleState.indoor` now carries it. See [AUDIT-2026-11-30.md](AUDIT-2026-11-30.md). |
| this pass | **Navigation speech interrupts.** Menu, list, bag, battle, naming and PC cursor moves flush the previous line instead of queueing behind it; a fast scroll used to leave the voice a second or more behind the pad, which is what made the menus feel sluggish. |
| this pass | **The voice is the player's.** `EmeraldAccessibility` and `SetupVoice` no longer force `Locale.US`, which replaced the voice chosen inside the chosen engine with that engine's default; an English device keeps its locale, with US English as the fallback. |
| this pass | **Voice engine is a list, not a cycle.** The launcher row opens the installed engines with the current one marked (TalkBack reads it; with TalkBack off the launcher's own voice reads the options), instead of showing one engine per tap. |
| this pass | **Cues no longer duck the game's audio.** `A11yCues` used `USAGE_ASSISTANCE_ACCESSIBILITY`, which Android treats as speech for ducking, so every cue lowered the game's music and sound effects for its duration. Earcons now use `USAGE_ASSISTANCE_SONIFICATION`. Text-to-speech ducking is Android's own behaviour and is unchanged; the engine's audio path is not in this worktree. |
| this pass | **Signs and the other look cues actually sound.** Two bugs: the nav layer marked a look announced before checking `play_cue`'s return, so a cue dropped by the cooldown or the global gap was never retried (a sign after a door was silent for good); and `A11yCues` played `SoundPool` ids before they had decoded, so each cue was silent the first time it was needed — and a sign is usually approached once. |
| this pass | **Drag scrolling paces its presses.** A step waits for the previous press to be released instead of one per frame, so a swipe no longer merges into a held direction that runs past the row under the thumb. |
| this pass | **Every spoken setting is on the launcher.** The launcher wrote only `Read game text`, `Detail`, `Speech rate` and the voice engine; the seven pad-command options (`read-key`, `repeat-key`, `stop-key`, `save-key`, `load-key`, `next-slot-key`, `state-menu-key`) existed only in the manifest, where a blind player could never change them. Each is now a row on the Spoken interface card that opens a list of buttons (L, R, Select, Start, A, B, None) and is spoken with TalkBack off. This is a standing rule in `AGENTS.md`: a setting with no launcher row does not exist. |
| this pass | **Menu/list navigation presses survive the pad sampler.** Touch macros and drag scrolling tapped a direction for one frame, which Emerald's once-per-frame pad sample drops — a tap sometimes selected nothing, a swipe step moved no cursor, and a cursor that never moved was never announced. Navigation now holds four frames (`kNavPressFrames`) and a drag emits one move per frame. |
| this pass | **Menu labels no longer poison dialogue.** The "this window holds labels" set was never cleared, so after one Yes/No prompt every battle sentence printed into the message window was filed as a menu label and never spoken; it now resets whenever no menu or battle choice is up. |
| this pass | **A cursor moved to while a message box is up is spoken.** `item_speech` treated any visible message box as "the cursor is not what the player is looking at", which made every YES/NO move silent; navigation callers now bypass that guard. |
| this pass | **The print-poll fallback stays on.** It used to switch off for the rest of the session the first time the hooked printer fired, so text printed through any other path was captured by neither — it now polls whenever the hook has been quiet for a second. |
| this pass | **Speech rate is slow / medium / fast, and it is heard.** The three values were slow/normal/fast with multipliers 0.8/1.3, close enough to 1.0 that a player changing the row heard nothing — and the launcher row only rewrote the file, so the launcher itself never changed speed. The row now applies the new rate to the launcher's own voice before it speaks the confirmation, the game reads 0.7/1.0/1.5, and the stored value is `medium` (an older `normal` file is read as medium, not reset). `SpeechRate.java` is the one table shared by the row, the state file and Android. |
| this pass | **The voice inside the engine is chosen, not assumed.** The launcher had a **Voice engine** row but nothing that named a voice: `setLanguage()` installs that engine's default voice for the locale, so any engine choice still sounded like stock Google TTS. New **Voice** row lists `TextToSpeech.getVoices()` for the chosen engine (locale, quality, network need, with "Engine default" first), stores the voice name in app preferences, and applies it with `setVoice()` after `setLanguage()` in both the launcher (`SetupVoice`) and the game (`EmeraldAccessibility`). Changing the engine clears the stored voice, because voice names are engine-specific. |
| this pass | **A recreated activity no longer keeps cue ids from a dead pool.** `A11yCues.attach()` built a new `SoundPool` but kept the id/loaded/waiting tables from the previous one, so every cue looked "already loaded" against ids the new pool had never seen. `attach()` now empties the tables and releases the old pool first. |
| this pass | **The text decoder was wrong in three ways, and one fallback read half its buffer.** Against the decomp's `src/text.c`, PLAY_BGM and PLAY_SE carry a 16-bit id (two parameter bytes, not one); a `0xFD` placeholder skipped one byte too many, eating the first character after it; and `&`, `+`, `%`, `=`, `;`, `<`, `>`, `·` and `×` decoded to nothing, so "TATE & LIZA" read "TATE  LIZA" and "about 70% of the sea" read "about 70 of the sea". The `gStringVar4` fallback also decoded 500 of the string buffer's 1000 bytes, so its long intro pages were still cut mid-sentence. The decoder now lives in `src/accessibility/emerald_text_decode.h` with `tests/text_decode_test.cpp` (29 checks) pinning every case. |
| this pass | **Pad A is a real confirm.** `dispatchKeyEvent` translates the pad's `BUTTON_A`/`BUTTON_1` into `DPAD_CENTER` and lets the platform activate whatever has focus, so list rows and dialogs — not just buttons — are reachable from a controller on the launcher. |

Compile checks performed in this workspace (not device tests):

* `emerald_a11y.cpp` builds with the project's configured Ninja target.
* All twenty-six `emerald_*` test entries pass (13 programs): extended view,
  hotkeys, settings, HP readout, terrain, Trick House tables, state slots, the
  charmap decoder (`tests/text_decode_test.cpp`, 29 checks), cue retry
  (`tests/cue_retry_test.cpp`, 21 checks), the cue layer under sustained load
  (`tests/cue_stress_test.cpp`, 3,264 checks over 12,000 frames), the device cue
  player against recording Android stubs (`tests/jvm/run.sh`, 48 cue checks, run
  as a CTest entry; skipped when no JDK is present), and the fourteen entries of
  `tests/pc_box_speech_test.cpp` (`read` 6 checks, `bounds` 3, `null` 2,
  `sheet` 15, `restore` 2, `move_switch` 3, `options` 9, `trainer_card` 4,
  `party_egg` 2, `pokedex` 4, `summary` 10, `summary_extra` 7,
  `battle_fallback` 2, `long_text` 4), for 26 CTest entries total.
* All spoken-Android Java files compile with `javac 17` against the Robolectric
  `android-all` jar, together with the engine's `GbaSetupActivity`,
  `GbaGameActivity`, `GbaGameConfig`, `GbaNative`, `NativeSaveStore` and a
  one-class `org.libsdl.app.SDLActivity` stub (see commands below).
* `RateCheck` (plain JVM, same package as the launcher classes) runs the
  speech-rate table and the state-file round trip: 19/19 pass, including an old
  `normal` file reading as medium and a new file never writing `normal`.
* `tests/run-extended-view.sh` builds and runs `extended_view_test` against the
  real engine headers, from the external `gbarecomp` checkout (`GBARECOMP_ROOT`,
  default `./gbarecomp`; the script prints the clone command when it is absent).
  Passes; no engine sources are copied into this repository.
* `tests/jvm/run.sh` compiles the real accessibility classes against recording
  Android stubs and asserts what the engine was asked to do: 35/35 pass
  (slow/medium/fast -> `setSpeechRate` 0.7/1.0/1.5 before speech, a chosen voice
  -> `setVoice` with that `Voice`, an engine -> that engine's `getVoices()` as
  the list, legacy `normal` -> medium, the game's attach applying engine+voice+
  rate). `tests/jvm/run.sh --old e2acc16^` fails 22 of 30, which is the proof
  the assertions cover the change. No device or SDK needed; the script finds
  `javac` from `JAVA_HOME`, PATH, or `~/.toolchain`.
* The five addresses the spoken layer reads directly (`gPokemonStoragePtr`,
  `sCursorArea`, `sCursorPosition`, `gMapHeader`, `gBackupMapLayout`) match the
  imported decomp data symbols in `variants/emerald/symbols/` (address, region
  and size). The decompiled game *source* is not in this repository
  (`third_party/pokeemerald` is empty), so no source-level comparison was
  possible.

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

### Native (needs a configured build, a ROM and a BIOS)

A fresh chat may not have `build/` or the gitignored dumps. Check before
running anything:

```sh
ls -d build variants/emerald/roms/emerald_usa.gba gbarecomp/bios/gba_bios.bin
```

If any is missing: the ROM and BIOS are the player's own dumps and cannot be
downloaded here, and the native build needs the recompiled corpus produced from
the ROM. In that case the CI path below is the only one that works; do not
configure CMake expecting it to find a ROM. In this worktree all three exist
and `build/` is already configured.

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

Running the game headless. In this worktree the ROM is at
`variants/emerald/roms/emerald_usa.gba` and the BIOS at
`gbarecomp/bios/gba_bios.bin`; both are gitignored and absent from a fresh
clone (the path in older notes, `gbarecomp/bios/bios.bin`, is wrong):

```sh
./build/EmeraldRecomp --bios gbarecomp/bios/gba_bios.bin \
  --rom variants/emerald/roms/emerald_usa.gba --tcp 19892 \
  --frames 400000000 --save artifacts/playtest/emerald.sav \
  variants/emerald/game.toml
```

The TCP debug port is **19892**; the harness drivers are in
`artifacts/playtest/` (`README.md` explains them). Dev-only tools are compiled
out unless the build enables them (`EMERALD_DEVTOOLS=ON`).

### Java compile check (no Android SDK/Gradle needed)

This VM has **no JDK or Android SDK** by default. The check used here downloads
a JDK (~190 MB) and the Robolectric platform jar (~180 MB) into `/tmp`
(ephemeral; re-download after a restore). The `cd /tmp/a11ycheck` is deliberate:
the stub and `out/` are relative to it, the sources are absolute via
`$WORKSPACE`.

```sh
# run from the repo root: this is the only absolute path javac needs below
WORKSPACE=$(git rev-parse --show-toplevel)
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

Dispatch it **on `feature/puzzle-playtest`**, not `main`. `gh` is **not
installed** in this VM: use the GitHub integration tool
`GITHUB_CREATE_A_WORKFLOW_DISPATCH_EVENT` (owner `LandonMoran`, repo
`EmeraldRecomp`, workflow id `android-apk.yml`, ref
`refs/heads/feature/puzzle-playtest`), or Actions → Android APK → Run workflow
in a signed-in browser.

CI runs are serialised (a second dispatch waits for the first), and a run takes
roughly **17–25 minutes**. Run #10's artifact zip is 143.3 MB; the debug APK
inside is roughly 148 MB (debug builds keep full symbols).

Download and verify (run #10 facts checked 2026-11-30):

1. Fetch the artifact with the GitHub integration tool
   `GITHUB_DOWNLOAD_AN_ARTIFACT` (`owner: LandonMoran`, `repo: EmeraldRecomp`,
   `artifact_id: 15338317760`). It returns a short-lived pre-signed `s3url`. The
   zip is 143,335,014 bytes, SHA-256
   `15587f4aa7815ed4571fc67bcefbd2fa4ad3cf4f9908c740f3556b5c981412bd` — equal to
   GitHub's own artifact digest.
2. Download and unpack (the pre-signed URL expires in about an hour; ask the
   tool again for a fresh one):

   ```sh
   curl -fsSL -o /tmp/run10.zip "<the s3url from the tool>"
   sha256sum /tmp/run10.zip        # must match the digest above
   unzip -q /tmp/run10.zip -d /tmp/run10
   APK=/tmp/run10/app-debug.apk
   ```

3. Verify the APK itself — cheap, and needs no Android SDK:

   ```sh
   sha256sum "$APK"   # 6ffa614cf799c74825c81220d641cea99d5bd4cd359cc446bcf376eed36154e1
   md5sum "$APK"      # 7702ba082961945213a7ffa1934e1fa3
   stat -c '%s bytes' "$APK"   # 147768394

   # no ROM/save data may be packaged
   unzip -Z1 "$APK" | grep -Ei '\.(gba|sav|gbs)$' || echo "clean: no ROM/save entries"

   # package + launcher (binary AndroidManifest.xml, UTF-16 strings)
   unzip -p "$APK" AndroidManifest.xml | strings -el \
     | grep -E 'com\.mstan\.emeraldrecomp|EmeraldSetupActivity'

   # the 2026-11-30 Java class is really in the build
   for f in $(unzip -Z1 "$APK" | grep -E '^classes.*\.dex$'); do
     unzip -p "$APK" "$f" | strings \
       | grep -q 'Lcom/mstan/emeraldrecomp/accessibility/VoiceSettings;' \
       && echo "VoiceSettings in $f"
   done

   # v2+ signing block
   python3 -c "import sys; d=open(sys.argv[1],'rb').read(); print('APK Sig Block 42:', b'APK Sig Block 42' in d[-2*1024*1024:])" "$APK"
   ```

   Run #10 passes all of them: package `com.mstan.emeraldrecomp`, launcher
   `com.mstan.emeraldrecomp.accessibility.EmeraldSetupActivity`, `libmain.so`
   for `arm64-v8a` and `x86_64`, `VoiceSettings` in `classes2.dex`, signing
   block present, no ROM/save entries. Debug builds are large and debug-signed
   (never publish to Play); `adb` is not installed here, so installing needs a
   machine with platform-tools (`adb install -r app-debug.apk`).

GitHub artifacts expire (90 days by default). If the id is gone, dispatch the
workflow again and use the new id. Do not reuse a gofile/pixeldrain link from an
earlier session — those were old builds.

### The carried engine patch

The pinned `gbarecomp` (`62b6a94`) predates the host-audio bridge changes: its
`recomp_audio_drc.h` still parks the servo on the pre-pull fill, keeps a 0.5%
correction clamp and a 12 ms fixed control interval, and `runtime.cpp` drains
only one 2048-frame block per video frame (which strands 2341 frames per frame
at 262144 Hz and crackles continuously). `patches/gbarecomp-audio-bridge.patch`
carries the fix for that revision — eight files, including the two new headers
`host_audio_config.h` and `host_audio_pump.h` — and the APK workflow applies it
immediately after checkout, failing the build if it no longer applies. It was
checked against a pristine `62b6a94` worktree with `git apply --check`.

To apply it to a local checkout: `git -C gbarecomp apply
../patches/gbarecomp-audio-bridge.patch`. Remove the patch and the workflow step
when the engine carries the fix and this repo's submodule pointer moves to it;
the pin bump is the only change needed at that point.

## Device checklist for the next agent (unverified changes)

Run these on a real Android device with a controller and, separately, TalkBack.
This VM has **no `adb` and no device**; do this on the player's phone or a
machine with platform-tools connected to it.

1. Open the app with the ROM already imported → the **launcher appears every
   time**, narrates its whole page, and **Play** starts the game.
2. **Voice engine** row: opens the list of engines ("System default" first, the
   current one marked) and the chosen one is spoken. Pick the engine the player
   actually uses (the one configured for their screen reader is often *not* the
   system default), then confirm the launcher's own voice changes immediately and
   the game speaks with it after Play. Also confirm a voice selected for that
   engine in Android's text-to-speech settings is the one heard — the game used
   to force US English over it.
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
  recompiled corpus. A fresh chat also has **no `build/`**: `ninja`/`ctest`
  errors there are an environment gap, not a regression — say so instead of
  reporting a failed test.
* `artifacts/apk/` (built APK + upload scripts) and `artifacts/playtest/p6_*.py`
  (abandoned room-6 solvers) are **untracked**; `artifacts/playtest/trick_house.py`
  has an uncommitted `to_overworld()` helper. They are not part of the build and
  a fresh clone will not have them.
* The Trick House room-2 search log in `PUZZLE_PLAYTEST.md` predates the final
  solve; trust the status banner and the audit, not the older prose.
* The spoken layer must never write guest memory. If a fix seems to need a
  memory write, the design is wrong — read the state and press keys instead.

## Fresh-agent smoke test

Five minutes, no rebuild needed. Expected: the docs commit on top of
`0ddf4d3`, all three paths present, 24/24 test entries passing.

```sh
cd "$(git rev-parse --show-toplevel)"
git log --oneline -3
ls -d build variants/emerald/roms/emerald_usa.gba gbarecomp/bios/gba_bios.bin
export PATH="$PWD/.toolvenv/bin:$PATH"
ctest --test-dir build -R '^emerald_' --output-on-failure
```

If `build/` is absent, skip the `ctest` line and say so: that is an environment
gap (a new chat has no build products), not a failing test.

## Suggested first actions

1. Read `CLAUDE.md`, this file, `docs/ACCESSIBILITY.md`, then the audit's
   *Release readiness* section.
2. Device-test the run #10 APK against the checklist above; fix what fails and
   rebuild via CI. With no device available, hand the APK and checklist to the
   player and record their answers instead of claiming it works.
3. If the user asks for room 6/7: the cue module and arm/rotation tables are in
   `src/accessibility/emerald_trick_house.cpp` and the abandoned solver notes in
   `artifacts/playtest/p6_model.py`; the unresolved blockers are recorded in the
   audit. Do not resume unprompted.
4. Keep docs evidence-backed: every behavioural claim needs a transcript or a
   build/test result behind it.
