"""One continuous session: cold boot -> truck -> Littleroot -> house -> clock
-> Route 101 -> Birch -> first battle. No dev warps, no memory pokes.

Movement uses emerald_touch_walk, the layer's own tap-to-walk planner (the
same path a sighted player draws with a finger); interactions are single
emerald_a11y_action presses. Usage: python3 artifacts/playtest/session.py <phase>
"""

import sys
import time

sys.path.insert(0, "artifacts/playtest")
from play import Game  # noqa: E402


def log(*a):
    print(*a, flush=True)


def state(g):
    try:
        st = g.status()
    except Exception as e:  # noqa: BLE001
        return {"err": str(e)}
    return {
        "frame": st.get("frame"),
        "scene": st.get("scene"),
        "menu": st.get("menu"),
        "message": (st.get("message") or "")[:60],
        "loc": g.loc(),
        "pos": g.pos(),
        "lock": g.lock(),
        "box": g.msgbox(),
    }


def free(g, need=3, frames=900):
    """Wait until the field is playable for `need` consecutive samples."""
    for _ in range(frames):
        g.frames(1)
        if g.lock() == 0 and g.msgbox() == 0 and g.status().get("scene") == "overworld":
            need -= 1
            if need <= 0:
                return True
        else:
            need = 3
    return False


def press(g, action="confirm", settle=70):
    g.act(action, settle)


def through_dialogue(g, limit=40, idle=6):
    """Press A through a cutscene: one press per stage, stop when the field
    stays free for `idle` samples."""
    quiet = 0
    for i in range(limit):
        if g.lock() == 0 and g.msgbox() == 0:
            quiet += 1
            if quiet >= idle:
                log("  dialogue done after", i, "presses")
                return True
        else:
            quiet = 0
        press(g)
    return g.lock() == 0 and g.msgbox() == 0


def walk(g, x, y, tries=3):
    for t in range(tries):
        g.c.cmd("emerald_touch_walk", x=x, y=y)
        for _ in range(600):
            g.frames(6)
            if g.msgbox() or g.status().get("menu"):
                log("  walk interrupted by a box/menu at", g.pos())
                return False
            if tuple(g.pos()) == (x, y):
                log("  walked to", (x, y))
                return True
        log("  walk to", (x, y), "did not arrive, at", g.pos(), "try", t + 1)
    return False


def phase_truck(g):
    log("phase truck: state", state(g))
    if not free(g, need=5, frames=20000):
        log("  field never freed in the truck")
        return False
    log("  field free at", g.pos(), "loc", g.loc())
    if tuple(g.pos()) != (2, 2):
        log("  NOTE: spawn is not (2,2):", g.pos())
    for i in range(2):
        press(g, "right", settle=60)
        log("  after right", i + 1, "pos", g.pos(), "loc", g.loc())
    for _ in range(2000):
        g.frames(4)
        if g.loc() != (9, 0):
            break
    log("  now", state(g))
    return g.loc() == (9, 0)


def phase_mom(g):
    log("phase mom: state", state(g))
    ok = through_dialogue(g, limit=40)
    log("  after mom", state(g))
    return ok


def phase_house(g):
    log("phase house: state", state(g))
    through_dialogue(g, limit=10, idle=4)
    log("  free?", state(g))
    if not walk(g, 8, 2):
        return False
    for _ in range(2000):
        g.frames(2)
        if g.loc() == (1, 1):
            break
    log("  upstairs:", state(g))
    return g.loc() == (1, 1)


def phase_clock(g):
    log("phase clock: state", state(g))
    through_dialogue(g, limit=10, idle=4)
    if not walk(g, 5, 2):
        return False
    press(g, "up", settle=40)   # face the clock on the wall
    press(g, "confirm")
    log("  clock interaction:", state(g))
    for i in range(12):
        st = state(g)
        log("   ", i, st)
        if st.get("box") == 0 and st.get("lock") == 0 and \
                st.get("menu") in (None, False, "None"):
            if i >= 2:
                break
        press(g)
    log("  after clock", state(g))
    return True


def phase_exit(g):
    log("phase exit: state", state(g))
    through_dialogue(g, limit=10, idle=4)
    walk(g, 7, 1)     # 2F down-warp
    for _ in range(1500):
        g.frames(2)
        if g.loc() == (1, 0):
            break
    log("  1F:", state(g))
    through_dialogue(g, limit=8, idle=3)
    walk(g, 8, 8)     # door
    for _ in range(1500):
        g.frames(2)
        if g.loc() == (9, 0):
            break
    log("  outside:", state(g))
    return g.loc() == (9, 0)


def phase_route101(g):
    log("phase route101: state", state(g))
    through_dialogue(g, limit=8, idle=3)
    # North edge of Littleroot connects to Route 101 (no warp).
    for step in range(60):
        press(g, "up", settle=40)
        if g.loc() != (9, 0):
            break
    log("  crossed to", state(g))
    for _ in range(40):
        if g.loc() != (9, 0):
            break
        press(g, "up", settle=40)
    log("  route101?", state(g))
    return g.loc() != (9, 0)


def phase_birch(g):
    log("phase birch: state", state(g))
    for _ in range(400):
        g.frames(8)
        if g.lock() or g.msgbox() or g.status().get("menu"):
            break
    log("  scene:", state(g))
    return True


PHASES = {
    "truck": phase_truck,
    "mom": phase_mom,
    "house": phase_house,
    "clock": phase_clock,
    "exit": phase_exit,
    "route101": phase_route101,
    "birch": phase_birch,
}

if __name__ == "__main__":
    g = Game(timeout=600.0)
    log("boot state", state(g))
    name = sys.argv[1] if len(sys.argv) > 1 else "truck"
    t0 = time.time()
    ok = PHASES[name](g)
    log("phase", name, "->", ok, "in", round(time.time() - t0, 1), "s")
    g.c.cmd("savestate_save")
    log("saved state at", state(g))
