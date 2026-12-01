#!/usr/bin/env python3
"""Trim, fade and level the accessibility cue WAVs in place.

Why this exists
---------------
`tools/import_pokemon_access_sfx.py` copies cues out of Pokemon Access's `gba/`
folder, which holds *game audio captures*, not designed earcons. Two properties
of those captures made the whole cue layer sound quiet and half-length on a
phone:

* **Level.** They are recorded at whatever gain the capture had: `door.wav`
  peaked at -6 dBFS while `menu_click.wav` peaked at 0 dBFS, so the door cue was
  half the loudness of a cursor click and sat under the game's music.
* **Length.** `step.wav` is 0.53 s and `step_grass.wav` 0.86 s, while the step
  cue fires every 100 ms (a 6-frame cooldown at 60 fps). Footsteps therefore
  wanted nine SoundPool streams on their own, and the pool had six: every door,
  stairs or wall cue had its stream stolen by a footstep ~100 ms in, which is
  heard as "the door sound is gone" and "all the cues are quiet".

So a step sound must be shorter than the interval between steps, and every cue
must peak at the same place. This script does both, deterministically, so the
result can be re-derived from the imported files.

Rules
-----
* leading/trailing silence (below -45 dBFS) is removed;
* a class cap: footsteps 0.20 s, everything else 0.80 s;
* 8 ms fade-out so a cut never clicks;
* peak-normalised to -1.5 dBFS.

Usage: python3 tools/normalize_a11y_sfx.py [--check]
`--check` only reports what would change (exit 1 if anything would).
"""
from __future__ import annotations

import glob
import os
import struct
import sys
import wave

DIR = os.path.join("android", "app", "src", "main", "assets", "a11y", "sfx")
TARGET_PEAK = 10 ** (-1.5 / 20.0)          # -1.5 dBFS
SILENCE = 10 ** (-45 / 20.0)               # -45 dBFS
STEP_CAP = 0.20
DEFAULT_CAP = 0.80
FADE = 0.008


def cap_for(name: str) -> float:
    return STEP_CAP if name.startswith("step") else DEFAULT_CAP


def process(path: str, check: bool) -> tuple[str, bool]:
    name = os.path.splitext(os.path.basename(path))[0]
    with wave.open(path) as w:
        params = w.getparams()
        frames = w.readframes(params.nframes)
    width = params.sampwidth
    if width != 2:
        return f"{name:16s} skipped ({width * 8}-bit)", False
    samples = list(struct.unpack("<%dh" % (len(frames) // 2), frames))
    channels = params.nchannels
    rate = params.framerate
    if not samples:
        return f"{name:16s} skipped (empty)", False

    peak = max(max(samples), -min(samples)) or 1
    floor = peak * SILENCE

    # Index of the first and last sample that is audible in any channel.
    def loud(i: int) -> bool:
        base = i * channels
        return any(abs(samples[base + c]) > floor for c in range(channels))

    first = 0
    while first * channels < len(samples) and not loud(first):
        first += 1
    last = len(samples) // channels - 1
    while last > first and not loud(last):
        last -= 1

    cap = int(cap_for(name) * rate)
    first = max(0, first - int(0.005 * rate))          # keep a little lead-in
    last = min(len(samples) // channels - 1, first + cap - 1)
    kept = samples[first * channels:(last + 1) * channels]

    # Fade the tail so a trimmed sample ends without a click.
    fade = min(int(FADE * rate), (last - first + 1))
    for i in range(fade):
        gain = 1.0 - (i + 1) / fade
        frame_index = (last - first - i) * channels
        for c in range(channels):
            kept[frame_index + c] = int(kept[frame_index + c] * gain)

    new_peak = max(max(kept), -min(kept)) or 1
    scale = (TARGET_PEAK * 32767.0) / new_peak
    out = [max(-32768, min(32767, int(round(s * scale)))) for s in kept]

    changed = out != samples
    note = ""
    if changed:
        note = (f"{name:16s} {len(samples) // channels / rate:.3f}s"
                f" -> {(last - first + 1) / rate:.3f}s, peak"
                f" {20 * __import__('math').log10(peak / 32767):+.1f}"
                f" -> {20 * __import__('math').log10(max(abs(min(out)), abs(max(out))) / 32767):+.1f} dBFS")
        if not check:
            with wave.open(path, "wb") as w:
                w.setparams(params)
                w.writeframes(struct.pack("<%dh" % len(out), *out))
    else:
        note = f"{name:16s} unchanged"
    return note, changed


def main() -> int:
    check = "--check" in sys.argv
    paths = sorted(glob.glob(os.path.join(DIR, "*.wav")))
    if not paths:
        print(f"no WAVs under {DIR}")
        return 1
    changed = 0
    for path in paths:
        note, did = process(path, check)
        print(note)
        changed += bool(did)
    print(f"{len(paths)} files, {changed} {'would change' if check else 'rewritten'}")
    return 1 if (check and changed) else 0


if __name__ == "__main__":
    sys.exit(main())
