# Upstream engine PR: ready, blocked on push credentials

The audio fix for the engine is **committed and ready**, but this sandbox cannot
push it: it has no git credentials for `mstan/gbarecomp` (the account's
`permissions.push` there is `false`) and no credentials for any fork either, so
`git push https://github.com/LandonMoran/gbarecomp` fails with *"No anonymous
write access"*. Forks already exist:

* `LandonMoran/gbarecomp` (forked from `mstan/gbarecomp`)
* `LandonMoran/recomp-audio-core` (forked from `mstan/recomp-audio-core`)

## What is ready

Two commits, prepared against current upstream `main` in this workspace's
engine checkout (`~/scratch/gbarecomp`), plus the same two patches as mail files
next to this file.

| Repository | Branch | Commit | Patch |
| --- | --- | --- | --- |
| `mstan/recomp-audio-core` | `fix/servo-post-pull-fill-and-rate-estimate` | `535e633` | `0002-Serve-the-fill-servo-from-the-post-pull-cushion-and-.patch` |
| `mstan/gbarecomp` | `audio/gba-host-bridge-2026-11-30` | `4024638` | `0001-host-audio-drain-every-rate-block-per-frame-size-the.patch` |

`4024638` bumps the `external/shared-cores/recomp-audio-core` pointer to
`535e633`, so the engine PR only builds and only passes `audio_drc_tests` once
the core commit is reachable at the URL in `.gitmodules`. **Merge order: core
first, engine second.** Until the core branch is pushed, a clone of the engine
branch will fail its submodule checkout.

Both commits are the audio fix only: no accessibility, no Emerald-specific code.
They touch `src/runtime/recomp_audio_drc.h` (core), `host_audio_config.h`,
`host_audio_pump.h`, `host_window.cpp`, `runtime.cpp`, `CMakeLists.txt`,
`tests/runtime/audio_drc_test.cpp` and `tests/runtime/audio_playback_test.cpp`.

## Finishing it

With credentials for the two forks:

```sh
cd ~/scratch/gbarecomp/external/shared-cores/recomp-audio-core
git push https://github.com/LandonMoran/recomp-audio-core.git \
    fix/servo-post-pull-fill-and-rate-estimate

cd ~/scratch/gbarecomp
git push https://github.com/LandonMoran/gbarecomp.git \
    audio/gba-host-bridge-2026-11-30
```

Then open the two pull requests (web UI or `gh pr create`):

1. `LandonMoran/recomp-audio-core:fix/servo-post-pull-fill-and-rate-estimate`
   → `mstan/recomp-audio-core:main`
2. `LandonMoran/gbarecomp:audio/gba-host-bridge-2026-11-30`
   → `mstan/gbarecomp:main`, body noting the merge order above.

Alternatively the patches apply standalone:

```sh
git clone https://github.com/mstan/recomp-audio-core.git && cd recomp-audio-core
git checkout -b fix/servo-post-pull-fill-and-rate-estimate
git am 0002-Serve-the-fill-servo-from-the-post-pull-cushion-and-.patch
```

(The engine patch carries the submodule pointer, so it needs the core commit to
exist first; to review it without that, `git am --reject` and bump the pointer
yourself after the core PR merges.)

## What is measured

`audio_drc_tests` at 65536 → 65536 and 65536 → 48000, before → after:

| Case | Before | After |
| --- | --- | --- |
| Steady fill vs target | one callback quantum low (target − 15.6/21.3 ms) | 61.5/62.5 and 86.3/85.3 ms |
| 200 ms producer stall | silence until refill | 0 ms silence, recovery 66/99 ms |
| 500 ms producer stall | ring drained, cut | concealed 198/208 ms, recovery 63/98 ms |
| 95% / 90% producer | underruns (0.5% clamp cannot follow) | zero underruns, 0 ms silence |
| 262144 Hz per-frame drain | 2341 frames stranded per frame, ring overrun | every rate-tagged block drained |

The per-frame drain numbers come from `audio_playback_tests` and the mixer ring
capacity; the concealment and fill numbers come from the same suite that this
workspace runs with the core patch applied.
