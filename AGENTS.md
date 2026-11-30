# AGENTS.md — read this before changing anything

This repository is the Pokémon Emerald static recompilation plus its **spoken
interface for blind players**. Before working, read, in order:

1. [`CLAUDE.md`](CLAUDE.md) — the execution contract this repo builds under.
2. [`docs/HANDOFF.md`](docs/HANDOFF.md) — current branch, build, what is
   verified, what is open, and the exact commands. **It is self-contained.**
3. [`docs/ACCESSIBILITY.md`](docs/ACCESSIBILITY.md) — how the spoken interface
   behaves, and [`docs/PLAYABILITY_AUDIT.md`](docs/PLAYABILITY_AUDIT.md) for what
   has actually been proven by ear.

## Current state (2026-11-30)

* Work on the branch the user names. PR #2 was squash-merged into `main` as
  `76a51e3`, so `main` now contains the accessibility audit; the current
  edge-case pass is `audit/edge-cases-2026-11-30`. The Android build described
  here is commit `0ddf4d3`; handoff documentation commits follow on top (run
  `git log`).
* Android CI run #10 succeeded on that commit; the APK artifact is
  `emeraldrecomp-debug-apk` id `15338317760` on run `46329627854`.
* The latest Android changes (voice-engine picker, whole-screen read, launcher
  always shown, gamepad A on the launcher) are **compile-checked, not
  device-tested**. `docs/HANDOFF.md` has the device checklist.

## Non-negotiables

* **Never commit ROMs, BIOS images or decomp source.** The ROM is supplied by
  the player; only SHA-1-gated symbol metadata is in the repo.
* **Do not fabricate PASS results.** Every playability claim quotes a spoken
  line and names a transcript in `artifacts/playtest/reports/`.
* **Do not blame the engine/ROM without proof.** mGBA is the oracle.
* **The spoken layer is read-only.** It never writes guest memory or calls guest
  code; it steers the game only with synthesized key presses.
* **Every setting is reachable from the Android launcher.** An installed APK's
  files and its `mods/state.toml` are not things a blind player can open, so a
  value that exists only in the manifest or only in a document does not exist.
  A new option gets a row on the launcher's Spoken interface card (and in the
  game's own Mods menu); never tell a player to edit a file.
* **Puzzles are solved pad-only.** Dev hooks are for setup only (map warp,
  puzzle variables, flags, party repair); no HP/SaveBlock writes.
* Generated C in `variants/emerald/generated/` is rebuilt, never edited.
* Do not resume the Trick House room 6/7 solver unless the user asks.

## Quick checks

```sh
export PATH="$PWD/.toolvenv/bin:$PATH"
ls -d build           # a new chat starts without build products
ninja -C build CMakeFiles/EmeraldRecomp.dir/src/accessibility/emerald_a11y.cpp.o
ctest --test-dir build/cmake-check -R '^emerald_'   # expected: 24/24 (11 programs)
```

If `build/` is missing, that is an environment gap (no ROM/BIOS corpus), not a
failing test; say so instead of reporting a regression.

Java compile-check and the APK CI procedure are in
[`docs/HANDOFF.md`](docs/HANDOFF.md#build-and-verify).
