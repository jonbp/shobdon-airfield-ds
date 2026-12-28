#!/usr/bin/env python3
"""Checks that everything standing on the ground is drawn standing on the ground.

Runs the ROM headlessly, visits every airfield in the menu and from the air, and measures the drawn polygons themselves
(see `audit` in tests/headless/main.cpp).  Usage: visual_audit.py [filter]   Results go to build/audit/.

Filters: menu, approach, look, monkey (random buttons), flight (flight_fast: jets at low level).

Known false alarms, both in the tower view, when the camera jumps to its next spot: a large SKY THROUGH GROUND count lasting a frame
or two, and a few dozen frames of missing ground while the scenery round the new spot loads.
"""
import concurrent.futures as cf, math, os, random, re, struct, subprocess, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = ROOT + "/build/audit"


def airfields():
    d = open(ROOT + "/nitrofs/airfields.bin", "rb").read()
    for i in range(struct.unpack("<H", d[:2])[0]):
        o = 4 + i * 120
        x, z, p0, p1, p2 = struct.unpack("<5f", d[o + 24:o + 44])
        ax, az, bx, bz, w = struct.unpack("<4fH", d[o + 48:o + 66])
        yield i, d[o:o + 16].split(b"\0")[0].decode(), x, z, p0, (ax, az, bx, bz)


FIELDS = list(airfields())
START = "wait 60\n%spress START\nuntil g_state 4 == 1 900\npress START\nuntil g_state 4 == 2 900\n"


def poke_setup(*v):
    return "".join(f"poke setup+{i * 4} 4 {x}\n" for i, x in enumerate(v))


SCEN = {"menu": "wait 60\npress START\nuntil g_state 4 == 1 900\nwait 60\npress UP\npress UP\npress UP\npress UP\npress UP\naudit on flicking quickly through every airfield\n"
        + "press RIGHT 3\nwait 6\n" * 28 + "audit off\naudit on pausing at every airfield\n" + "press RIGHT 3\nwait 100\n" * 28 + "audit off\n"}
for i, name, x, z, p0, (ax, az, bx, bz) in FIELDS:
    L = math.hypot(bx - ax, bz - az)
    ux, uz = (bx - ax) / L, (bz - az) / L
    s = START % poke_setup(2, 1, i, 0, 1, 0) + "press X\n"
    for d in (6400, 5600, 4800, 4000, 3200, 2400, 1600, 800):
        px, pz = ax - ux * d, az - uz * d
        if max(abs(px), abs(pz)) > 80500:
            continue
        s += f"poke fl+8 d {px:.0f}\npoke fl+24 d {pz:.0f}\npoke fl+16 d {p0 + 60 + d * 0.06:.0f}\n"
        s += "wait 90\n" + (f"audit on {name} from {d} m\nwait 6\naudit off\n")
    SCEN[f"approach_{i:02d}"] = s
# Any direction, height and time of day: jump the aircraft to random places around each field, looking roughly towards it.
for i, name, x, z, p0, _ in FIELDS:
    r = random.Random(100 + i)
    s = START % poke_setup(2, [1, 4, 6][i % 3], i, 0, r.choice([0, 1, 2, 3]), 0) + "press X\n"
    for n in range(8):
        d, brg, alt = r.uniform(300, 8500), r.uniform(0, 2 * math.pi), r.choice([40, 90, 200, 450, 900, 1500])
        px, pz = x + math.sin(brg) * d, z - math.cos(brg) * d
        if max(abs(px), abs(pz)) > 80500:
            continue
        h = brg + math.pi + r.uniform(-0.5, 0.5)
        pose = f"poke fl+8 d {px:.0f}\npoke fl+24 d {pz:.0f}\npoke fl+16 d {p0 + alt:.0f}\n"
        pose += f"poke fl+32 f {math.sin(h):.4f}\npoke fl+36 f 0\npoke fl+40 f {-math.cos(h):.4f}\npoke fl+44 f {math.cos(h):.4f}\npoke fl+48 f 0\npoke fl+52 f {math.sin(h):.4f}\npoke fl+56 f 0\npoke fl+60 f 1\npoke fl+64 f 0\n"
        pose += f"poke fl+68 f {45 * math.sin(h):.2f}\npoke fl+72 f 0\npoke fl+76 f {-45 * math.cos(h):.2f}\n"
        s += pose + "wait 170\n" + pose + f"wait 4\naudit on {name} look {n}: {d:.0f} m out, {alt} m up\nwait 6\naudit off\n"
    SCEN[f"look_{i:02d}"] = s
for i in range(8):
    SCEN[f"monkey_{i}"] = f"wait 60\naudit on random buttons {i}\nmonkey {i + 1} 7000\naudit off\nshot end\n"
# Every aircraft in turn on the top screen, picked in the hangar as fast as the buttons allow, and then slowly
SCEN["menu_hangar"] = "wait 60\npress START\nuntil g_state 4 == 1 900\nwait 60\ntouch 130 45\nwait 5\npress A\nuntil page 4 == 4 5\naudit on flicking quickly through the hangar\n" \
    + ("press RIGHT 3\nwait 4\n" * 14 + "press LEFT 3\nwait 4\n" * 14) * 2 + "audit off\naudit on looking at every aircraft\n" + "press RIGHT 3\nwait 90\n" * 14 + "audit off\n"
# The fastest and the largest, low down and banked, at speeds the scenery was not first made for
for n, ac, v, alt, bank in (("typhoon", 11, 330, 60, 0), ("typhoon_bank", 11, 230, 90, 60), ("typhoon_high", 11, 380, 2500, 0), ("jumbo_bank", 10, 120, 150, 25), ("mosquito_bank", 14, 130, 60, 45)):
    h = math.radians(80)
    f, r, b = (math.sin(h), -math.cos(h)), (math.cos(h), math.sin(h)), math.radians(bank)
    v9 = [f[0], 0, f[1], r[0] * math.cos(b), -math.sin(b), r[1] * math.cos(b), r[0] * math.sin(b), math.cos(b), r[1] * math.sin(b), f[0] * v, 0, f[1] * v]
    pose = f"poke dbgHold 4 1\nwait 3\npoke fl+8 d -30000\npoke fl+24 d -4000\npoke fl+16 d {alt + 330}\n" + "".join(f"poke fl+{32 + i * 4} f {x:.4f}\n" for i, x in enumerate(v9))
    pose += "poke ct+20 1 0\npoke ct+12 f 1\npoke g_started 1 1\npoke dbgHold 4 0\n"
    SCEN[f"flight_fast_{n}"] = START % poke_setup(0, ac, 12, 0, 1, 0) + "press X\npress X\n" + pose + f"wait 60\naudit on fast and low, {n}\nwait 500\nshot a\nwait 400\nshot b\npeek fl+168 f agl\npeek fl+140 f ias\npeek dbgFps 4 fps\naudit off\n"
# Whole flights from tests/scenarios.py, and the same again at other times of day in the outside views.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emulator
import scenarios
FLYING = "until g_state 4 == 2 900\n"
for i, (n, s) in enumerate(scenarios.SCEN.items()):
    if FLYING not in s or n.startswith(("touch", "pages", "glider_touch")):
        continue
    head, tail = s.split(FLYING, 1)
    SCEN[f"flight_{n}"] = f"{head}{FLYING}audit on flight {n}\n{tail}audit off\n"
    sky, views = i % 4, 1 + i % 3
    if n == "photo": sky = 2                                # (the dark would cost it a star)
    head = re.sub(r"poke setup\+16 4 \d", f"poke setup+16 4 {sky}", head)
    SCEN[f"flight_{n}_b"] = f"{head}{FLYING}" + "press X\nwait 2\n" * views + f"audit on flight {n}, time {sky}, view {views}\n{tail}audit off\n"


def run(name):
    d = f"{OUT}/{name}"
    os.makedirs(d, exist_ok=True)
    open(d + "/script.txt", "w").write(emulator.summer(SCEN[name]))
    p = emulator.run([ROOT + "/build/dsrun", ROOT + "/ShobdonAirfieldDS.nds", d + "/script.txt", d, "--elf", ROOT + "/build/ShobdonAirfieldDS.elf", "--jit", "--fast"], 300)
    open(d + "/log.txt", "w").write(p.stdout + p.stderr)
    return name, p.stdout + p.stderr


def judge(name, log):
    """What is wrong in the log of one run: a list of lines."""
    out = []
    if "GAME STOPPED" in log or "TIMEOUT" in log or "audit" not in log:
        out.append(f"FAIL {name} did not run: {log[-200:]}")
    for block in re.split(r"(?=\[\d+\] audit )", log)[1:]:
        label = re.search(r"audit (.*?): ", block).group(1)
        holes = int(re.search(r"missing ground (\d+)", block).group(1))
        bad = [f"missing ground in {holes} frames"] if holes > 15 else []       # a few frames in overview colours after a jump are fine
        m = re.search(r"SKY THROUGH GROUND.*?\)", block)
        if m: bad.append(m.group(0))
        m = re.search(r"TORN RUNWAY.*?\)", block)
        if m: bad.append(m.group(0))
        if "OVER POLYGON" in block: bad.append("over the polygon limit")
        for k, hi, lo, pc, ng in re.findall(r"\]   (\S+) +highest above ground +([-\d.]+) m .*?deepest below +([-\d.]+) m .*?too much ([\d.]+)%, nothing beneath ([\d.]+)%", block):
            if k in ("runway", "paint", "building") and (float(pc) > 0.5 or float(ng) > (25 if k != "building" else 60)):
                bad.append(f"{k} +{hi}/{lo} m, {pc}% off, {ng}% over nothing")
        if bad:
            out.append(f"FAIL {label}: " + "; ".join(bad))
    return out


if __name__ == "__main__":
    pat = sys.argv[1] if len(sys.argv) > 1 else ""
    names = [n for n in SCEN if pat in n]
    fails = 0
    with cf.ThreadPoolExecutor(4) as ex:
        for name, log in ex.map(run, names):
            for line in judge(name, log):
                fails += 1
                print(line, flush=True)
    print(f"{fails} problem(s)" if fails else f"visual audit clean ({len(names)} runs)")
    sys.exit(fails > 0)
