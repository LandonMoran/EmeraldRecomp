#!/usr/bin/env python3
"""Generate navigation cues with the Python standard library only.

The ten original cues are Kenney's CC0 pack and the sign/trainer pair is made by
tools/make_a11y_cues.py (numpy + libsndfile). Those dependencies are not
available everywhere the project is built, and the footstep cues have to be
regenerable by anyone checking the repository, so this script uses nothing but
`wave` and `math`. It writes 22.05 kHz mono 16-bit WAV, which SoundPool decodes
exactly like the Ogg Vorbis files next to them.

What each cue has to do, in one line: the player must be able to tell, without
attention, that a step happened, and which of six surfaces it happened on. So
every step is short (40-90 ms), quiet, and different in *timbre* rather than
pitch - pitch differences at this length read as melody, which is confusing
when they arrive several times a second.

    step        a soft dull thud: ordinary floor
    step_grass  a brighter rustle with a fast decay
    step_sand   a longer, lower crunch
    step_water  a splash: noise that opens and closes
    step_ice    a bright tick under a short high ping
    step_ash    a muffled thump, darker than sand
    wall        a dull double knock, deliberately unlike any step
    ladder      three short, even notes
    berry_tree  two bright notes
    stairs_ping a clean short ping, so a stair step is countable

Output: android/app/src/main/assets/a11y/sfx/{step,step_grass,step_sand,
step_water,step_ice,step_ash,wall,ladder,berry_tree,stairs_ping}.wav, peak -8 dBFS.

Run from the repository root:
    python3 tools/make_a11y_cues_stdlib.py
"""

import math
import os
import random
import wave

SR = 22050
OUT_DIR = os.path.join("android", "app", "src", "main", "assets", "a11y", "sfx")
PEAK = 0.4  # -8 dBFS: audible under the game's music without covering it


def n_frames(seconds):
    return max(1, int(round(SR * seconds)))


def noise(count, seed):
    rng = random.Random(seed)
    return [rng.uniform(-1.0, 1.0) for _ in range(count)]


def one_pole_lowpass(samples, cutoff_hz):
    """A single-pole low-pass. Enough to give each surface its own colour."""
    if not samples:
        return []
    a = 1.0 - math.exp(-2.0 * math.pi * cutoff_hz / SR)
    out = []
    state = 0.0
    for s in samples:
        state += a * (s - state)
        out.append(state)
    return out


def highpass(samples, cutoff_hz):
    low = one_pole_lowpass(samples, cutoff_hz)
    return [s - l for s, l in zip(samples, low)]


def envelope(count, attack=0.004, release=0.03, shape=1.0):
    """Raised-cosine attack and release so nothing starts or ends with a click."""
    env = [1.0] * count
    a = min(max(1, n_frames(attack)), count)
    for i in range(a):
        env[i] = 0.5 - 0.5 * math.cos(math.pi * i / a)
    r = min(max(1, n_frames(release)), count)
    for i in range(r):
        gain = 0.5 - 0.5 * math.cos(math.pi * i / r)
        env[count - 1 - i] *= gain ** shape
    return env


def decayed(count, decay_seconds):
    return [math.exp(-i / (SR * decay_seconds)) for i in range(count)]


def mix(*layers):
    count = max(len(layer) for layer in layers) if layers else 0
    out = [0.0] * count
    for layer in layers:
        for i, value in enumerate(layer):
            out[i] += value
    return out


def apply(samples, env):
    return [s * e for s, e in zip(samples, env)]


def burst(seconds, cutoff, seed, attack=0.003, release=0.03):
    count = n_frames(seconds)
    shaped = one_pole_lowpass(noise(count, seed), cutoff)
    return apply(shaped, envelope(count, attack, release))


def ping(freq, seconds, decay_seconds, gain=1.0):
    count = n_frames(seconds)
    tone = [math.sin(2.0 * math.pi * freq * i / SR) * gain for i in range(count)]
    return apply(tone, decayed(count, decay_seconds))


def thump(freq, seconds, decay_seconds, gain=1.0):
    """A low body: the sound of weight meeting ground."""
    count = n_frames(seconds)
    body = []
    for i in range(count):
        t = i / SR
        # A little downward glide makes it read as an impact, not a note.
        f = freq * (1.0 + 0.35 * math.exp(-t / 0.02))
        body.append(math.sin(2.0 * math.pi * f * t) * gain)
    return apply(body, decayed(count, decay_seconds))


def step_cue():
    return mix(thump(120.0, 0.06, 0.012, 0.7),
               burst(0.045, 1400.0, seed=11, release=0.02))


def grass_cue():
    return mix(burst(0.075, 4200.0, seed=23, release=0.03),
               burst(0.05, 6500.0, seed=24, attack=0.006, release=0.02))


def sand_cue():
    return mix(burst(0.10, 1800.0, seed=31, attack=0.008, release=0.05),
               thump(90.0, 0.09, 0.03, 0.25))


def water_cue():
    # A splash is noise that opens up and falls away, with a low body under it.
    count = n_frames(0.12)
    shaped = one_pole_lowpass(noise(count, 41), 3600.0)
    shaped = highpass(shaped, 400.0)
    env = []
    for i in range(count):
        t = i / SR
        rise = 1.0 - math.exp(-t / 0.012)
        fall = math.exp(-t / 0.045)
        env.append(rise * fall)
    return mix(apply(shaped, env), thump(160.0, 0.10, 0.03, 0.2))


def ice_cue():
    return mix(burst(0.03, 7000.0, seed=53, release=0.01),
               ping(2600.0, 0.07, 0.02, 0.25))


def ash_cue():
    return mix(burst(0.08, 900.0, seed=61, attack=0.006, release=0.04),
               thump(80.0, 0.07, 0.025, 0.4))


def stairs_ping():
    # Cleaner and a little lower than step_ice's tick-plus-ping, so a stair
    # reads as a locator rather than another surface. Short enough to count
    # steps by, and to repeat while the player is merely standing near stairs.
    return ping(1760.0, 0.07, 0.018, 0.9)


def wall_cue():
    # Two knocks, low and dull. Nothing else in the set repeats, so a wall is
    # never mistaken for a step, and the pair is long enough to not sound like
    # the game's own menu blips.
    first = mix(thump(95.0, 0.05, 0.02, 0.8), burst(0.02, 700.0, seed=71, release=0.01))
    second = mix(thump(80.0, 0.06, 0.025, 0.7), burst(0.02, 600.0, seed=72, release=0.01))
    gap = [0.0] * n_frames(0.025)
    return first + gap + second


def ladder_cue():
    note = apply(ping(700.0, 0.08, 0.04), envelope(n_frames(0.08)))
    gap = [0.0] * n_frames(0.035)
    return note + gap + note + gap + note


def berry_tree_cue():
    first = apply(ping(1150.0, 0.09, 0.045), envelope(n_frames(0.09)))
    second = apply(ping(1500.0, 0.12, 0.06), envelope(n_frames(0.12)))
    return first + [0.0] * n_frames(0.04) + second


CUES = {
    "step": step_cue,
    "step_grass": grass_cue,
    "step_sand": sand_cue,
    "step_water": water_cue,
    "step_ice": ice_cue,
    "step_ash": ash_cue,
    "wall": wall_cue,
    "ladder": ladder_cue,
    "berry_tree": berry_tree_cue,
    "stairs_ping": stairs_ping,
}


def write_wav(path, samples):
    peak = max(abs(s) for s in samples) if samples else 0.0
    scale = (PEAK / peak) if peak > 0 else 1.0
    frames = bytearray()
    for s in samples:
        value = int(max(-32767, min(32767, round(s * scale * 32767))))
        frames += value.to_bytes(2, "little", signed=True)
    with wave.open(path, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(SR)
        out.writeframes(bytes(frames))


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    for name, build in CUES.items():
        samples = build()
        path = os.path.join(OUT_DIR, name + ".wav")
        write_wav(path, samples)
        print("%s: %d bytes, %.2fs" % (path, os.path.getsize(path), len(samples) / SR))


if __name__ == "__main__":
    main()
