"""Bring the emulator up healthy for Trick House Puzzle 2.

Drives frames in small chunks (a single big run_frames read times out before the
reply arrives), logs progress, waits for the save block to appear, then reports
where the game is so the caller can apply the legal setup before room time.
"""
import sys
import time

sys.path.insert(0, "artifacts/playtest")
from pad import Pad


def log(msg):
    print(f"{time.strftime('%H:%M:%S')} {msg}", flush=True)


def connect(tries=30):
    for i in range(tries):
        try:
            p = Pad()
            p.status()
            return p
        except Exception as exc:  # noqa: BLE001
            log(f"connect retry {i}: {exc}")
            time.sleep(2)
    raise SystemExit("no emulator")


def drive(p, chunks, per=300):
    for i in range(chunks):
        t = time.time()
        p.frames(per)
        s = p.status()
        r = p.ask(cmd="emerald_dev_var", id=0x4044)
        log(f"chunk {i} frame {s.get('frame')} scene {s.get('scene')} "
            f"map {p.map_name()} level {r.get('value')} {r.get('error') or ''} "
            f"{round(time.time() - t, 1)}s")
        if r.get("value") is not None and s.get("scene") == "overworld":
            return True
    return False


if __name__ == "__main__":
    p = connect()
    ok = drive(p, int(sys.argv[1]) if len(sys.argv) > 1 else 60,
               int(sys.argv[2]) if len(sys.argv) > 2 else 300)
    log(f"overworld={ok} map={p.map_name()}")
    raise SystemExit(0 if ok else 1)
