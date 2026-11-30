# Upstream audio PRs: open

Both halves of the host-audio fix are now upstream for review.

| Repository | Pull request | Branch | Commit |
| --- | --- | --- | --- |
| `mstan/recomp-audio-core` | [#4](https://github.com/mstan/recomp-audio-core/pull/4) | `fix/servo-post-pull-fill-and-rate-estimate` | `edef343` |
| `mstan/gbarecomp` | [#134](https://github.com/mstan/gbarecomp/pull/134) | `audio/gba-host-bridge-2026-11-30` | `63e4ca0` |

Each is a single commit on top of upstream `main` (`6ac92a0` and `75540b2`), so
the diffs are the fix and nothing else: `+77/-9` in one core file, `+376/-26`
across the nine engine files.

**Merge order: core first, engine second.** The engine commit moves the
`external/shared-cores/recomp-audio-core` pointer to `edef343`, which only exists
in the fork until #4 merges; a recursive clone of the engine branch will fail its
submodule checkout until then. Once #4 lands, re-pin the pointer to the merged
commit and the engine branch is self-contained.

## How they were pushed

The workspace that produced the commits has no GitHub credential, and the GitHub
API cannot carry a file payload of the sizes involved (`runtime.cpp` is 269 KB,
`host_window.cpp` 173 KB), so the patches were moved the way git moves bytes and
the commits were built by a runner:

1. The two portable patches below were pushed to `upstream/audio-patches` in
   `LandonMoran/EmeraldRecomp`, which hosts them at a stable raw URL.
2. One `workflow_dispatch` job per fork checks out upstream `main`, applies the
   patch, and pushes the branch: `.github/workflows/push-servo-branch.yml` in
   `LandonMoran/recomp-audio-core` and `.github/workflows/push-host-audio-branch.yml`
   in `LandonMoran/gbarecomp`. The engine job resolves the core branch head with
   `git ls-remote` and writes it as the submodule gitlink, so the pin follows the
   core branch instead of a hardcoded SHA.

Both jobs are helpers in the forks, not part of either pull request: each branch
is cut from the upstream base commit, not from the fork's `main`.

## Test status, as reported in each PR

* Engine (PR #134): `ctest -R '^emerald_'` 26/26; `audio_drc_tests` and the new
  `audio_playback_tests` pass at both 65536 Hz and 48000 Hz device rates. The full
  suite is 45 passed with 168 not run, all of the latter needing a generated
  recompilation corpus that this checkout does not carry.
* Core (PR #4): `ctest` 4/5. `frozen_donor_differential` fails at its first
  `pair_pull` because `tests/oracles/gbarecomp.h` is a profile-agnostic reduced
  model of the pre-fix controller: it has no `delivery_profile` handling, calls
  the controller before the callback, and uses the fixed 12 ms `dt` and
  fixed-step baseline. Re-freezing it is a redesign of the donor rather than a
  copy of the diff, so `tests/` was left untouched rather than updated to match
  the new behaviour in the same commit.

## What is measured

`audio_drc_tests` at 65536 -> 65536 and 65536 -> 48000, before -> after
(target 62.5 / 85.3 ms):

| Case | Before | After |
| --- | --- | --- |
| Steady fill vs target | one callback quantum low (target - 15.6/21.3 ms) | 61.5/62.5 and 86.3/85.3 ms |
| 200 ms producer stall | silence until refill | 0 ms silence, recovery 66/99 ms |
| 500 ms producer stall | ring drained, cut | concealed 198/208 ms, recovery 63/98 ms |
| 95% / 90% producer | underruns (0.5% clamp cannot follow) | zero underruns, 0 ms silence |
| 262144 Hz per-frame drain | 2341 frames stranded per frame, ring overrun | every rate-tagged block drained |

## Files here

* `0001-host-audio-drain-every-rate-block-per-frame-size-the.patch` - the engine
  commit, applies to `75540b2`.
* `0002-Serve-the-fill-servo-from-the-post-pull-cushion-and-.patch` - the core
  commit, applies to `6ac92a0`.

Both apply with `git am` on the stated base. The engine patch carries the
submodule pointer, so apply it after the core commit exists, or drop that hunk
(`git am --reject`) and bump the pointer yourself.
