#!/usr/bin/env python3
"""Several consoles in headless melonDS, linked over its local wireless, played with real button presses.

    python3 tests/multiplayer.py [name-filter]    runs matching cases, two at a time, and prints a summary
"""
import concurrent.futures as cf
import os
import re
import sys

import emulator

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = os.environ.get("SCENARIO_OUT", ROOT + "/build/multiplayer")
MENU, FLY, PAUSE, RESULT = 1, 2, 3, 4                       # g_state
OFF, SCAN, JOIN, CLIENT, HOST, LOST = range(6)              # netState
SHIP = 136                                                  # bytes in a Ship
os.environ.setdefault("AIRWAIT", "25")                      # ms of real time a console waits for another; 25 is what the melonDS app has
RING = 1950000                                              # bytes of scenery in memory, at least; half of it while the wireless is on

TOGETHER = "wait 60\npress START\nuntil g_state 4 == 1 900\nwait 60\npress SELECT\nwait 20\n"


def host(n, extra=""):
    """Opens a flight and waits until n consoles are in it."""
    return TOGETHER + f"press A\nuntil netState 4 == {HOST} 300\nwait 30\n{extra}sync hosting\nuntil netMask 1 == {(1 << n) - 1} 1500\nwait 60\nsync joined\nwait 20\n"


def join(extra="", after=0):
    """Finds that flight and joins it; after: so many frames later than the others."""
    return TOGETHER + f"press DOWN\npress A\nuntil netState 4 == {SCAN} 300\nsync hosting\nuntil nfound 4 == 1 600\nwait {10 + after}\npress A\nuntil netMe 4 > 0 900\nwait 30\n{extra}sync joined\n"


def ship(i, what=(("flags", 0, 1), ("x", 4, "f"), ("y", 8, "f"), ("z", 12, "f"))):
    return "".join(f"peek ship+{i * SHIP + o} {t} {n}{i}\n" for n, o, t in what)


ME = "poke dbgHold 4 0\npeek fl+168 f agl\n"
START = f"press START\nuntil g_state 4 == {FLY} 900\nsync flying\n"
FLYING = f"until g_state 4 == {FLY} 900\nsync flying\n"
SCORE = "".join(f"peek mpGame+{o} 1 {n}\n" for n, o in (("phase", 0), ("blue", 10), ("red", 11))) + \
    "".join(f"peek ship+{i * SHIP + o} 1 {n}{i}\n" for i in range(2) for n, o in (("kills", 132), ("losses", 133)))
LAST = "press START\nuntil g_state 4 == 3 60\nwait 10\npress UP\n"      # the pause menu, on its last line


def fight(rivals, cpus, goal):
    return "press RIGHT\npress DOWN\n" + ("press RIGHT\n" if rivals else "") + f"wait 5\npoke mpGame+4 1 {cpus}\npoke mpGame+5 1 {goal}\nwait 10\nuntil mpGame+3 1 == {int(rivals)} 1\n"


def rounds(n):                                              # shot down: a new aircraft, and on
    return "".join(f"fight 1500\neither fl+200 4 == 0 mpGame 1 == 2 900\n" for _ in range(n)) + "until mpGame 1 == 2 1\nsync over\nwait 60\n" + SCORE + f"wait 400\nuntil g_state 4 == {RESULT} 1\nshot result\nsync seen\n"


def word(s):                                                # some letters as `until` compares them
    return int.from_bytes(s.encode(), "little")


HELD = "".join(f"until heldCraft+{i * 8 + 5} 1 == 0 1\npeek heldCraft+{i * 8 + 4} 1 held{i}\n" for i in range(4))      # no model that did not fit


CASES = {}
CASES["together"] = [                                       # take off side by side, and see each other where they are
    host(2) + "shot room\n" + START + "takeoff 28 262.7 3000\nwait 200\nsync up\n" + "peek fl+168 f agl\n" + ship(1) + "shot sees\npeek dbgFps 4 fps\nsync end\n",
    join() + "shot room\n" + FLYING + "wait 60\ntakeoff 28 262.7 3000\nwait 200\nsync up\n" + "peek fl+168 f agl\n" + ship(0) + "shot sees\nsync end\n"]
CASES["long_link"] = [                                      # the wireless used to go to sleep after 67 seconds
    host(2) + "never netMask 1 != 3 5400\nsync end\n",
    join() + f"never netState 4 != {CLIENT} 5400\nuntil netQuiet 4 < 10 1\nsync end\n"]
CASES["four"] = [
    host(4) + "shot room\n" + START + "wait 200\nuntil netMask 1 == 15 1\nshot line\npeek dbgFps 4 fps\nsync end\n",
    *[join(after=k * 40) + FLYING + "wait 200\nuntil netMask 1 == 15 1\nshot line\npeek dbgFps 4 fps\nsync end\n" for k in range(3)]]
CASES["against_cpu"] = [                                    # one side against a squadron of four, to the end; and once more
    host(2, fight(0, 4, 2)) + START + rounds(9) + f"press A\nuntil g_state 4 == {FLY} 900\nuntil mpGame 1 == 1 60\nuntil mpGame+10 1 == 0 1\nsync again\nwait 60\nsync end\n",
    join() + FLYING + rounds(9) + f"until g_state 4 == {FLY} 900\nuntil mpGame+10 1 == 0 60\nsync again\nwait 60\nsync end\n"]
CASES["rivals"] = [                                         # blue against red with two CPU pilots each; then to the lobby
    host(2, fight(1, 2, 2)) + START + rounds(9) + f"press RIGHT\npress A\nuntil g_state 4 == {MENU} 900\nuntil mpGame 1 == 0 60\nsync lobby\nwait 60\nshot lobby\nsync end\n",
    join("press DOWN\npress RIGHT\nwait 10\nuntil ship+%d 1 == 1 30\n" % (SHIP + 2)) + FLYING + rounds(9) + f"until g_state 4 == {MENU} 900\nsync lobby\nwait 60\nshot lobby\nsync end\n"]
CASES["late"] = [                                           # the others are flying already
    host(2) + START + "wait 100\nsync third\nuntil netMask 1 == 7 1500\nuntil ship+%d 1 & 1 900\nwait 60\nshot sees\nsync end\n" % (2 * SHIP),
    join() + FLYING + "wait 100\nsync third\nuntil netMask 1 == 7 1500\nsync end\n",
    TOGETHER + f"press DOWN\npress A\nuntil netState 4 == {SCAN} 300\nsync hosting\nsync joined\nsync flying\nsync third\nuntil nfound 4 == 1 600\npress A\nuntil netMe 4 > 0 900\nwait 40\nshot room\npress START\nuntil g_state 4 == {FLY} 900\nwait 60\nshot joined\nsync end\n"]
CASES["leaves"] = [                                         # one goes, and comes back
    host(2) + START + "wait 60\nuntil netMask 1 == 1 1500\nsync gone\nuntil netMask 1 == 3 1500\nsync back\nwait 60\nuntil g_state 4 == 2 1\nsync end\n",
    join() + FLYING + "wait 60\n" + LAST + f"shot pause\npress A\nwait 10\nshot sure\npress A\nuntil g_state 4 == {MENU} 900\nuntil netState 4 == {OFF} 60\nuntil ringSize 4 > {RING} 60\nwait 30\nshot left\nsync gone\n"
    + f"press DOWN\npress A\nuntil netState 4 == {SCAN} 300\nuntil nfound 4 == 1 600\nwait 30\npress A\nuntil netMe 4 > 0 900\nsync back\nsync end\n"]
CASES["host_leaves"] = [                                    # the client is told, and can fly alone afterwards with all its memory
    host(2) + START + "wait 60\nsync end\noff\n",
    join() + FLYING + f"wait 60\nsync end\nuntil g_state 4 == {MENU} 1500\nuntil netState 4 == {OFF} 60\nwait 30\nshot told\nuntil ringSize 4 > {RING} 60\npress B\nwait 30\nshot plan\npress START\nuntil g_state 4 == {FLY} 900\ntakeoff 28 262.7 3000\nuntil mpOn 1 == 0 1\n"]
CASES["host_lobby"] = [                                     # everybody back to the lobby, another game, off again
    host(2) + START + "wait 60\n" + LAST + f"shot pause\npress A\nwait 10\npress A\nuntil g_state 4 == {MENU} 900\nsync lobby\nwait 60\nshot lobby\n" + fight(0, 2, 5) + "wait 30\nsync changed\n" + f"press START\nuntil g_state 4 == {FLY} 900\nwait 60\nsync end\n",
    join() + FLYING + f"until g_state 4 == {MENU} 1500\nsync lobby\nsync changed\nuntil mpGame+2 1 == 1 60\nshot lobby\nuntil g_state 4 == {FLY} 900\nwait 60\nsync end\n"]
CASES["hands_off"] = [                                      # a menu does not stop the others, nor one's own aircraft
    host(2) + START + "takeoff 28 262.7 3000\nsync up\nwait 60\n" + ship(1) + "wait 120\n" + ship(1, (("X", 4, "f"),)) + "sync end\n",
    join() + FLYING + "wait 60\ntakeoff 28 262.7 3000\nsync up\npress START\nuntil g_state 4 == 3 60\nwait 200\nuntil fl+200 4 == 0 1\nshot pause\nsync end\npress B\n"]
CASES["pages"] = [                                          # hangar and airfield pages out of the lobby; the others see what was chosen
    host(2) + "press DOWN\nwait 5\nshot row\npress A\nwait 60\nshot field\npress DOWN\npress A\nwait 200\nshot chosen\npeek setup+8 4 field\nsync field\npress UP\npress UP\npress UP\nwait 5\npress A\nwait 60\nshot hangar\npress RIGHT\npress A\nwait 60\npeek setup+4 4 ac\nshot room\nsync end\n",
    join() + "sync field\nwait 60\npeek setup+8 4 field\nshot room\npress A\nwait 60\nshot hangar\npress RIGHT\npress A\nwait 60\npeek setup+4 4 ac\nsync end\n"]
CASES["clocks"] = [                                         # two clocks that disagree: it is as light as the host's says, and the other gets its own plan back
    "clock 2026 12 27 16 10\n" + host(2, "poke setup+32 4 1\nwait 70\nuntil setup+16 4 == 2 1\n") + "shot room\n" + START + "wait 60\nuntil setup+16 4 == 2 1\nsync end\n",
    "clock 2026 12 27 23 0\nwait 60\npoke setup+32 4 1\n" + join() + "until setup+16 4 == 2 200\nshot room\n" + FLYING + "wait 60\nuntil setup+16 4 == 2 1\nsync end\n"
    f"until g_state 4 == {MENU} 1500\nuntil netState 4 == {OFF} 60\nuntil setup+16 4 == 3 200\nuntil setup+32 4 == 1 1\n"]
CASES["crash"] = [                                          # the others see the fire, and the one who crashed is soon back
    host(2) + START + "wait 60\ntakeoff 28 262.7 3000\nsync up\nhold UP\nuntil fl+200 4 > 0 1800\nrel\nuntil fight+40 1 == 1 1\nwait 15\nshot fireball\nuntil fl+200 4 == 0 400\nuntil fight+40 1 == 0 1\n" + f"until g_state 4 == {FLY} 60\nwait 60\nshot back\nsync end\n",
    join() + FLYING + "wait 60\nsync up\nuntil npuff 4 == 0 1\nuntil npuff 4 > 12 1800\nshot sees\nuntil ship 1 !& 1 60\nuntil ship 1 & 1 900\nsync end\n"]

RADIO = "press SELECT\nwait 90\npress SELECT\nwait 60\n"      # instruments, map, radio
CASES["signals"] = [                                        # a phrase, a flare, smoke and a place to meet: each arrives at the other
    host(2) + START + "wait 100\n" + RADIO + "shot radio\nsync phrase\npress Y+A\nwait 60\nsync flare\npress Y+B\nwait 90\nsync smoke\npress Y+LEFT\nuntil mpSmoke 1 == 1 10\nwait 60\nsync mark\n"
    + "press SELECT\nwait 60\npress SELECT\nwait 90\ntouch 170 70\nuntil spot+12 1 == 1 30\npeek spot f meet_x\npeek spot+4 f meet_z\nsync marked\nwait 30\nshot meet\nsync end\n",
    join() + FLYING + "wait 100\n" + f"never said+8 4 == {word('ello')} 60\nsync phrase\nuntil said+8 4 == {word('ello')} 90\nshot phrase\nuntil flash f == 0 1\nsync flare\nuntil flash f > 0 90\nwait 30\nshot flare\n"
    + "until ship 1 !& 32 1\nsync smoke\nuntil ship 1 & 32 90\nwait 60\nshot smoke\nuntil spot+12 1 == 0 1\nsync mark\nuntil spot+12 1 == 1 600\nuntil follow 4 == 4 1\nsync marked\npeek spot f meet_x\npeek spot+4 f meet_z\nwait 30\npress SELECT\nwait 90\nshot meet\nsync end\n"]
CASES["secrets"] = [                                        # the other side does not hear plans, but it does hear a "Yes"
    host(2, fight(1, 0, 5)) + START + "wait 60\n" + RADIO + f"wait 200\nsync plan\npress Y+A\nuntil said+8 4 == {word('ttac')} 60\nwait 120\nsync yes\npress Y+UP\npress Y+UP\nwait 5\npress Y+A\nsync end\n",
    join("press DOWN\npress RIGHT\nwait 10\nuntil ship+%d 1 == 1 30\n" % (SHIP + 2)) + FLYING + f"wait 260\nsync plan\nnever said+8 4 == {word('ttac')} 110\nsync yes\nuntil said+8 2 == {word('es')} 120\nshot yes\nsync end\n"]
CASES["quit"] = [                                           # back to the launcher in the middle of it: first one, then the host
    host(2) + emulator.LAUNCHER + START + "wait 60\nuntil netMask 1 == 1 1500\nsync gone\nwait 60\nuntil g_state 4 == 2 1\n" + emulator.QUIT,
    join() + emulator.LAUNCHER + FLYING + "wait 60\n" + emulator.QUIT + "sync gone\n"]
LONG = 11                                                   # an airfield with room for a 747
CASES["jets"] = [                                           # large models, which each console has to find memory for
    host(4, f"poke setup+8 4 {LONG}\npoke setup+12 4 1\npoke mpGame+6 1 {LONG}\npoke mpGame+7 1 1\npoke setup+4 4 10\n") + "shot room\n" + START + "wait 200\nshot line\n" + HELD + "peek dbgFps 4 fps\nsync end\n",
    *[join(f"wait 20\npoke setup+4 4 {ac}\n", after=k * 40) + FLYING + "wait 200\nshot line\n" + HELD + "peek dbgFps 4 fps\npress X\nwait 60\nshot out\nsync end\n" for k, ac in enumerate((9, 11, 8))]]


def same(v, *names):
    return [f"{n}: {v['a'].get(n)} and {v['b'].get(n)}" for n in names if v["a"].get(n) != v["b"].get(n) or n not in v["a"]]


MOVED = {"hands_off": ("x1", "X1")}                          # two readings that must differ
SAME = {"signals": ("meet_x", "meet_z"), "against_cpu": ("phase", "blue", "red", "kills0", "kills1", "losses0", "losses1"), "rivals": ("phase", "blue", "red", "kills0", "kills1", "losses0", "losses1"), "pages": ("field",)}


def run(name):
    d = f"{OUT}/{name}"
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(f"{d}/{f}")
    rom, elf = f"{ROOT}/ShobdonAirfieldDS.nds", f"{ROOT}/build/ShobdonAirfieldDS.elf"
    paths = []
    for i, s in enumerate(CASES[name]):
        paths.append(f"{d}/{'abcd'[i]}.txt")
        open(paths[-1], "w").write(emulator.summer(s))
    links = [x for p in paths[1:] for x in ("--link", p)]
    p = emulator.run([ROOT + "/build/dsrun", rom, paths[0], d, "--elf", elf, "--jit", "--fast", *links], 300)
    open(d + "/log.txt", "w").write(p.stdout + p.stderr)
    log = [x for x in p.stdout.splitlines() if re.match(r"[a-d] \[", x)]
    bad = [x for x in log if "FAILED" in x or "TIMEOUT" in x] + [x for x in (p.stdout + p.stderr).splitlines() if "undefined" in x]
    vals = {c: dict(re.findall(rf"^{c} \[\d+\] (\w+) = (\S+)", p.stdout, re.M)) for c in "abcd"[:len(paths)]}
    bad += same(vals, *SAME.get(name, ()))
    bad += [f"{m} stands still" for m, n in [MOVED[name]] if vals["a"].get(m) == vals["a"].get(n)] if name in MOVED else []
    if p.returncode:
        bad.append(f"exit {p.returncode}")
    return name, bad, vals


if __name__ == "__main__":
    want = [n for n in CASES if len(sys.argv) < 2 or any(a in n for a in sys.argv[1:])]
    fails = 0
    with cf.ThreadPoolExecutor(2) as ex:
        for name, bad, vals in ex.map(run, want):
            fails += bool(bad)
            print(("FAIL " if bad else "ok   ") + f"{name:12}", " ".join(f"{c}.{k}={v}" for c in vals for k, v in vals[c].items()), *bad, sep="  ", flush=True)
    print(f"{len(want) - fails}/{len(want)} passed")
    sys.exit(fails > 0)
