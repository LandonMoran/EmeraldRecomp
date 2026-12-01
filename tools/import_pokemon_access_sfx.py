#!/usr/bin/env python3
"""Fetch the Pokemon Access cue set and install it as this layer's assets.

Pokemon Access (https://github.com/nuive/pokemon-access) ships a per-event WAV
set for the GBA games, and its sounds are the clearest of any project doing
this work: a step per surface, a distinct wall, cracked ice, thin ice, a hole
and the waterfall. The player asked for those files by name, so this script
fetches them and installs them under the names the cue table uses.

Provenance, stated plainly: the `gba/` files are 44.1 kHz stereo, 0.5-0.9 s
captures of the game's own sound effects, and the upstream repository carries
no licence. They are the game's audio, not the upstream author's original work.
The `common/` files are 8-bit mono at 22.05 kHz and come from the older
pokecrystal-access tone set. Nothing here is fetched at run time: the script is
meant to be run by a maintainer, and the WAVs it writes are committed.

Format: 8-bit samples are converted to signed 16-bit, because Android's WAV
decoder is reliable for 16-bit PCM and not for unsigned 8-bit. Sample rate and
channel count are left alone, so the cue sounds exactly as it does upstream
apart from the bit depth.

Run from the repository root:
    python3 tools/import_pokemon_access_sfx.py
"""

import os
import sys
import urllib.request
import wave

BASE = "https://raw.githubusercontent.com/nuive/pokemon-access/master/sounds/"
OUT_DIR = os.path.join("android", "app", "src", "main", "assets", "a11y", "sfx")

# Cue asset name -> file in the upstream sounds/ directory.
CUES = {
    "door": "gba/s_door.wav",
    "stairs_up": "common/s_stairup.wav",
    "stairs_down": "common/s_stairdown.wav",
    "step": "gba/s_default.wav",
    "step_grass": "gba/s_grass.wav",
    "step_water": "common/s_water.wav",
    "step_ice": "common/s_ice.wav",
    "wall": "common/s_wall.wav",
    "ice_crack": "gba/s_cracked_ice.wav",
    "thin_ice": "gba/s_thin_ice.wav",
    "waterfall": "common/s_waterfall.wav",
    "fall": "common/s_hole.wav",
    "menu_click": "gba/indicator.wav",
    "boulder": "gba/s_boulder.wav",
    "switch": "common/s_switch.wav",
}

# Assets this set supersedes. The player prefers .ogg over .wav, so an old Ogg
# with the same base name would keep winning and the import would be silent.
SUPERSEDED_OGG = ("door", "stairs_up", "stairs_down")


def fetch(name):
    url = BASE + name
    with urllib.request.urlopen(url, timeout=60) as response:
        return response.read()


def convert(raw, destination):
    """Rewrite a WAV as signed 16-bit PCM, preserving rate and channels."""
    src = os.path.join("/tmp", "pa_" + os.path.basename(destination))
    with open(src, "wb") as handle:
        handle.write(raw)
    with wave.open(src, "rb") as w:
        channels = w.getnchannels()
        rate = w.getframerate()
        width = w.getsampwidth()
        frames = w.readframes(w.getnframes())
    if width == 1:
        # 8-bit WAV is unsigned with 128 as zero.
        samples = [(b - 128) * 256 for b in frames]
        out = bytearray()
        for value in samples:
            out += max(-32768, min(32767, value)).to_bytes(2, "little", signed=True)
        frames = bytes(out)
        width = 2
    elif width != 2:
        raise SystemExit("%s: unsupported sample width %d" % (destination, width))
    with wave.open(destination, "wb") as out:
        out.setnchannels(channels)
        out.setsampwidth(width)
        out.setframerate(rate)
        out.writeframes(frames)
    return rate, channels, width, len(frames) / (rate * channels * width)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    for asset, upstream in CUES.items():
        destination = os.path.join(OUT_DIR, asset + ".wav")
        try:
            raw = fetch(upstream)
        except Exception as error:  # noqa: BLE001 - report and continue
            print("FAILED %s (%s): %s" % (asset, upstream, error))
            continue
        rate, channels, width, seconds = convert(raw, destination)
        print("%-12s <- %-22s %5d Hz %dch %dbit %.2fs %d bytes"
              % (asset, upstream, rate, channels, width * 8, seconds,
                 os.path.getsize(destination)))
    for asset in SUPERSEDED_OGG:
        stale = os.path.join(OUT_DIR, asset + ".ogg")
        if os.path.exists(stale):
            os.remove(stale)
            print("removed %s (superseded by the imported wav)" % stale)


if __name__ == "__main__":
    sys.exit(main())
