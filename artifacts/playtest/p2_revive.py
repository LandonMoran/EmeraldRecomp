"""Bring the emulator from a cold start to a playable Puzzle 2 state.

Frames are driven in small chunks because a single large run_frames read times out
before the reply arrives. The title screen needs START, the main menu needs A, and the
save block only exists once the game has loaded it.
"""
import subprocess
import sys
import time

sys.path.insert(0, "artifacts/playtest")
from pad import Pad
from party_build import rewrite_species, set_moves

CMD = ["./build/EmeraldRecomp", "--bios", "gbarecomp/bios/bios.bin",
       "--rom", "variants/emerald/roms/emerald_usa.gba", "--tcp", "19892",
       "--frames", "40000000", "--save", "artifacts/playtest/emerald.sav",
       "variants/emerald/game.toml"]


def log(msg):
    print(f"{time.strftime('%H:%M:%S')} {msg}", flush=True)


def start_emulator():
    if subprocess.run(["pgrep", "-f", "EmeraldRecomp"], capture_output=True).returncode == 0:
        log("emulator already running")
        return
    with open("artifacts/playtest/emulator-quest.log", "w") as fh:
        subprocess.Popen(CMD, stdout=fh, stderr=subprocess.STDOUT, start_new_session=True)
    log("emulator started")
    time.sleep(12)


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


def to_overworld(p, rounds=60):
    for i in range(rounds):
        p.frames(300)
        s = p.status()
        mp = p.map_name()
        log(f"frame {s.get('frame')} {s.get('scene')} {mp} menu={s.get('menu')}")
        if s.get("scene") == "overworld":
            # the save is loaded once the save block answers; the map reads [14, 0]
            # until the player is put back into the room
            r = p.ask(cmd="emerald_dev_var", id=0x4044)
            if r.get("value") is not None:
                return True
            p.confirm(26)
            p.frames(120)
            continue
        if s.get("scene") == "title_menus" or s.get("scene") == "other":
            p.start(30)
        else:
            p.confirm(26)
        p.frames(120)
    return False


def setup(p):
    out = {}
    out["flag"] = p.ask(cmd="emerald_dev_flag", id=2153, set=1)
    out["item"] = p.ask(cmd="emerald_dev_give", item=344)
    out["level"] = p.ask(cmd="emerald_dev_var", id=0x4044, set=7)
    return out


if __name__ == "__main__":
    start_emulator()
    pad = connect()
    if not to_overworld(pad):
        raise SystemExit("never reached the overworld")
    log(f"map {pad.map_name()} scene {pad.status().get('scene')}")
    log(f"setup {setup(pad)}")
    dump = subprocess.run([sys.executable, "-u", "artifacts/playtest/party_build.py", "--dump"],
                          capture_output=True, text=True).stdout
    log("party:\n" + dump.strip())
    if "species': 255" in dump:
        from tcp import Conn
        conn = Conn()
        for slot in (0, 1):
            rewrite_species(conn, slot, 280)
            set_moves(conn, slot, [249, 53, 52, 64])
        log("party repaired")
    log(f"level {pad.ask(cmd='emerald_dev_var', id=0x4044)['value']} "
        f"p2 {pad.ask(cmd='emerald_dev_var', id=0x40AC)['value']} map {pad.map_name()}")
