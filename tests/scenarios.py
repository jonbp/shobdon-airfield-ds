#!/usr/bin/env python3
"""End-to-end flights in headless melonDS, flown with real button presses.

    python3 tests/scenarios.py [name-filter]      runs matching scenarios in parallel, prints a summary
"""
import concurrent.futures as cf
import math
import os
import struct
import subprocess
import sys

import emulator

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = os.environ.get("SCENARIO_OUT", ROOT + "/build/scenarios")
VAPP = [28.3, 31.9, 35.0, 26.8, 31.9, 41.2, 47.0, 53.0, 57.6, 68.9, 72.0, 70.0, 41.2, 50.4, 53.0]
VROT = [21, 28, 31, 0, 27, 33, 43, 49.4, 55.6, 66.9, 72.0, 62.8, 36.0, 43.2, 45.3]
NAMES = ["c42", "c152", "pa28", "ask21", "chipmunk", "pitts", "spitfire", "citation", "bae146", "a320", "b747", "typhoon", "twinstar", "mustang", "mosquito"]
JETS = {7: (0, 1), 8: (10, 1), 9: (8, 1), 10: (11, 1), 11: (0, 1)}           # where they fly from: airfield, runway end


def fields():
    d = open(ROOT + "/nitrofs/airfields.bin", "rb").read()
    out = []
    for i in range(struct.unpack_from("<H", d)[0]):
        o = 4 + i * 120
        name, code, nr, ns, x, z, p0, p1, p2, el, first = struct.unpack_from("<16s6sBBfffffhH", d, o)
        rw = [struct.unpack_from("<ffffHBBBB", d, o + 48 + r * 24) for r in range(nr)]
        out.append(dict(name=name.rstrip(b"\0").decode(), x=x, z=z, p=(p0, p1, p2), rw=rw))
    return out


F = fields()


def end(field, e):
    r = F[field]["rw"][e >> 1]
    a, b = (r[0], r[1]), (r[2], r[3])
    if e & 1:
        a, b = b, a
    f = F[field]
    el = f["p"][0] + f["p"][1] * (a[0] - f["x"]) + f["p"][2] * (a[1] - f["z"])
    return a, b, el


def start(mission, ac, field, e, sky=1, wx=0, assist=2):
    s = "wait 60\n"
    for i, v in enumerate((mission, ac, field, e, sky, wx, assist)):
        s += f"poke setup+{i * 4} 4 {v}\n"
    return s + "press START\nuntil g_state 4 == 1 900\npress START\nuntil g_state 4 == 2 900\npress X\npress X\n"


RESULT = "wait 40\nshot result\n" + "".join(
    f"peek result+{o} {t} {n}\n" for o, t, n in ((0, 1, "landed"), (4, 4, "stars"), (8, 4, "points"), (12, 4, "sink"), (16, 4, "off"), (20, 4, "dist"), (28, 4, "gates"), (32, 1, "runway")))


def land(ac, field, e, maxf=9000):
    a, b, el = end(field, e)
    return f"land {a[0]:.0f} {a[1]:.0f} {b[0]:.0f} {b[1]:.0f} {el:.1f} {VAPP[ac]} {maxf}\n"


def final(ac, field=0, e=1, **k):
    return start(2, ac, field, e, **k) + "wait 200\nshot final\n" + land(ac, field, e) + "shot down\n" + RESULT


GATES = [(-1500, 160, 420), (-2180, 1500, 850), (-1200, 3165, 1000), (1500, 2830, 1000), (2560, 1300, 750), (1750, -215, 330)]
SCEN = {f"final_{n}": final(i, *JETS.get(i, (0, 3 if i == 3 else 1))) for i, n in enumerate(NAMES)}
SCEN["final_welshpool"] = final(1, 1, 1)
SCEN["final_birmingham"] = final(2, 8, 1, sky=3)
SCEN["final_breeze"] = final(1, wx=1)
el0 = F[0]["p"][0]
SCEN["circuit"] = start(1, 1, 0, 1) + "takeoff 28 262.7 3000\n" + "".join(
    f"goto {x} {z} {el0 + ft * 0.3048:.0f} 60 44 6000\nshot gate{i}\n" for i, (x, z, ft) in enumerate(GATES)) + land(1, 0, 1) + RESULT
for i in (0, 2, 4, 5, 6, 12, 13, 14):
    SCEN[f"takeoff_{NAMES[i]}"] = start(0, i, 0, 1) + f"takeoff {VROT[i]} 262.7 3000\nwait 120\nshot climb\npeek dbgFps 4 fps\npeek dbgT+36 4 us\n"
for i, (f, e) in JETS.items():                              # off, wheels and flaps up on the climb, a turn at speed, the view from the front seat
    a, b, el = end(f, e)
    hdg = math.degrees(math.atan2(b[0] - a[0], a[1] - b[1])) % 360
    SCEN[f"takeoff_{NAMES[i]}"] = start(0, i, f, e) + f"shot parked\ntakeoff {VROT[i]} {hdg:.1f} 4000\npress Y+RIGHT\npress Y+UP\nwait 60\npress Y+UP\npress Y+UP\n" \
        f"goto {b[0] + math.sin(math.radians(hdg)) * 6000:.0f} {b[1] - math.cos(math.radians(hdg)) * 6000:.0f} {el + 400:.0f} 400 {VAPP[i] * 1.7:.0f} 6000\nshot climb\npeek fl+140 f ias\npeek fl+168 f agl\n" \
        "hold A+LEFT\nwait 240\nshot turn\nrel\nwait 120\npress X\npress X\nwait 60\nshot cockpit\npeek dbgFps 4 fps\npeek dbgT+36 4 us\npeek dbgPoly 4 poly\nuntil fl+200 4 == 0 1\n"
TOUR = [(2521, -2905, 1100), (4425, -6110, 1500), (811, -8529, 1500), (-8512, -3421, 1500), (-10073, 4316, 1500), (-803, 2567, 1000)]
TOUR_UP = start(3, 6, 0, 1) + "takeoff 43 262.7 3000\npress Y+RIGHT\npress Y+UP\n"


def tour_leg(i):
    x, z, ft = TOUR[i]
    return f"goto {x} {z} {el0 + ft * 0.3048:.0f} 200 85 9000\nshot stop{i}\nuntil gate 4 == {i + 1} 60\n"


SCEN["tour_1"] = TOUR_UP + "".join(tour_leg(i) for i in range(3))
# second half starts over Wigmore Castle, as if the first three hoops had just been flown
SCEN["tour_2"] = TOUR_UP + f"poke fl+8 d 0\npoke fl+24 d -8300\npoke fl+16 d {el0 + 457:.0f}\npoke gate 4 3\n" + "".join(tour_leg(i) for i in range(3, 6)) + \
    f"goto 3800 300 {el0 + 190:.0f} 400 60 9000\npress Y+RIGHT\npress Y+DOWN\n" + land(6, 0, 1) + RESULT
SCEN["soaring"] = start(4, 3, 0, 3, wx=2) + "wait 120\nhold DOWN\nuntil fl+204 1 == 0 4000\nrel\nwait 600\nshot glide\npeek fl+168 f agl\npeek fl+200 4 crash\n" + \
    "until fl+200 4 == 0 1\nuntil fl+168 f > 200 1\n"
# placed under a cloud south-east of the field: circling there must gain the 2500 ft the mission asks for
SCEN["thermal"] = start(4, 3, 0, 3, wx=2) + f"wait 120\nhold DOWN\nuntil fl+204 1 == 0 4000\nrel\npoke fl+8 d 1600\npoke fl+24 d 1600\npoke fl+16 d 400\n" + \
    "hold LEFT\n" + "wait 1500\npeek fl+168 f agl\npeek fl+112 f lift\n" * 5 + "until goalDone 1 == 1 9000\nshot top\nuntil fl+200 4 == 0 1\n"
SCEN["touch"] = start(0, 1, 0, 1) + """touch 28 145
wait 30
shot map
touch 160 180
wait 30
touch 32 180
wait 20
touch 80 175
until ct+16 4 == 1 5
touch 80 145
until ct+16 4 == 0 5
touch 235 135 10
until ct+12 f > 0.95 5
touch 235 186 10
until ct+12 f < 0.05 5
touch 130 175
wait 5
press START
until g_state 4 == 3 30
press DOWN
press DOWN
press DOWN
press A
wait 5
until g_state 4 == 3 1
until armed 1 == 1 1
press A
until g_state 4 == 2 900
until ct+12 f < 0.05 1
press START
wait 5
touch 128 175
wait 5
until g_state 4 == 3 1
touch 128 175
until g_state 4 == 1 900
shot menu
"""
# every page, once with the buttons and once with the stylus; options must take effect and survive
SCEN["pages"] = """wait 60
press A
until g_state 4 == 1 900
wait 20
press LEFT
press A
until page 4 == 1 5
shot controls
press A
until page 4 == 5 5
shot icons
press B
until page 4 == 1 5
touch 215 180
until page 4 == 5 5
touch 128 180
until page 4 == 1 5
press B
until page 4 == 0 5
press RIGHT
press RIGHT
press RIGHT
press A
until page 4 == 2 5
press A
until optMusic 1 == 0 5
press DOWN
press RIGHT
until optTips 1 == 0 5
press DOWN
press A
until optRadio 1 == 0 5
press DOWN
press RIGHT
until optSeason 1 == 1 5
until season 4 == 0 20
press LEFT
until optSeason 1 == 0 5
until season 4 == 1 20
press DOWN
press A
until setup+28 4 == 1 5
press DOWN
press RIGHT
until optFail 1 == 1 5
shot options
press X
until page 4 == 6 5
shot credits
press B
until page 4 == 2 5
press DOWN
press RIGHT
press A
until page 4 == 6 5
touch 128 180
until page 4 == 2 5
touch 215 180
until page 4 == 6 5
press A
until page 4 == 2 5
press B
until page 4 == 0 5
touch 215 180
until page 4 == 2 5
touch 200 33
until optMusic 1 == 1 5
touch 200 53
until optTips 1 == 1 5
touch 200 73
until optRadio 1 == 1 5
touch 200 93
until optSeason 1 == 1 5
touch 40 93
until optSeason 1 == 0 5
touch 200 113
until setup+28 4 == 0 5
touch 200 133
until optFail 1 == 0 5
touch 128 180
until page 4 == 0 5
touch 30 60
touch 130 60
until page 4 == 3 5
shot chooser
touch 78 45
press A
until page 4 == 0 5
until setup+8 4 == 1 5
wait 60
press A
until page 4 == 3 5
press DOWN
press B
until setup+8 4 == 1 5
touch 245 30
until setup 4 == 1 5
until setup+8 4 == 0 5
touch 245 60
wait 5
until setup+8 4 == 0 1
shot fixed
touch 70 30
touch 70 30
until setup 4 == 12 5
until setup+4 4 == 1 1
shot airship
touch 70 30
until setup 4 == 11 5
until setup+4 4 == 1 1
shot race
touch 70 30
until setup 4 == 10 5
until setup+4 4 == 1 1
touch 70 30
until setup 4 == 9 5
until setup+4 4 == 1 1
shot sightseeing
touch 70 30
touch 70 30
touch 70 30
touch 70 30
until setup 4 == 5 5
until setup+4 4 == 1 1
shot dogfight
touch 70 30
until setup 4 == 4 5
until setup+4 4 == 3 1
touch 245 30
until setup 4 == 5 5
until setup+4 4 == 1 1
until setup+20 4 == 1 1
touch 245 30
touch 245 30
touch 245 30
touch 245 30
touch 245 30
touch 245 30
touch 245 30
touch 245 30
until setup 4 == 0 5
until setup+4 4 == 1 1
until setup+20 4 == 1 1
touch 40 180
until page 4 == 1 5
press START
until page 4 == 0 5
touch 128 180
until g_state 4 == 2 900
press START
until g_state 4 == 3 30
touch 128 90
until page 4 == 1 5
touch 128 180
until page 4 == 0 5
touch 128 115
until page 4 == 2 5
press B
wait 5
until g_state 4 == 3 1
touch 128 55
until g_state 4 == 2 60
"""
# the logbook and the passport, with buttons and with the stylus; the clock is the fifth choice for the time of day
SCEN["logbook"] = """clock 2026 12 27 15 42
wait 60
press A
until g_state 4 == 1 900
press X
until page 4 == 7 5
shot empty
press A
until page 4 == 8 5
press DOWN
until ssel 4 == 7 5
press LEFT
until ssel 4 == 6 5
press UP
until ssel 4 == 6 5
touch 250 120
until ssel 4 == 27 5
press RIGHT
until ssel 4 == 27 5
shot passport
press B
until page 4 == 7 5
press B
until page 4 == 0 5
touch 178 180
until page 4 == 7 5
touch 220 180
until page 4 == 8 5
touch 128 180
until page 4 == 7 5
touch 128 180
until page 4 == 0 5
press UP
press UP
press UP
press LEFT
press LEFT
until setup+32 4 == 1 5
until setup+16 4 == 2 1
shot clock
press RIGHT
until setup+32 4 == 0 5
until setup+16 4 == 0 1
press LEFT
until setup+32 4 == 1 5
press LEFT
until setup+32 4 == 0 5
until setup+16 4 == 3 1
"""
# the hangar: buttons and stylus, an airliner moves to an airfield that is long enough, Back and other missions give the old choice back
SCEN["hangar"] = """wait 60
press A
until g_state 4 == 1 900
touch 130 45
wait 10
press A
until page 4 == 4 5
press RIGHT
until setup+4 4 == 2 5
press DOWN
until setup+4 4 == 6 5
press RIGHT
press RIGHT
until setup+4 4 == 14 5
press RIGHT
until setup+4 4 == 7 5
shot jets
press B
until page 4 == 0 5
until setup+4 4 == 1 5
until setup+8 4 == 0 5
press A
until page 4 == 4 5
touch 178 110
until setup+4 4 == 10 5
until setup+8 4 == 0 5
touch 178 110
until page 4 == 0 5
until setup+8 4 == 11 5
wait 60
shot jumbo
touch 245 30
until setup 4 == 1 5
until setup+4 4 == 1 5
until setup+8 4 == 0 5
touch 70 30
until setup 4 == 0 5
until setup+4 4 == 10 5
until setup+8 4 == 11 5
touch 245 45
until setup+4 4 == 11 5
until setup+8 4 == 0 5
touch 245 30
touch 245 30
touch 245 30
touch 245 30
until setup 4 == 4 5
until setup+4 4 == 3 5
touch 245 30
until setup 4 == 5 5
until setup+4 4 == 11 5
press A
wait 5
until page 4 == 0 1
touch 130 45
wait 5
touch 130 45
until page 4 == 4 5
touch 28 40
wait 5
until setup+4 4 == 0 5
touch 178 75
until setup+4 4 == 13 5
wait 40
shot fighters
touch 40 180
until page 4 == 0 5
until setup+4 4 == 13 5
"""
AIM = f"poke fl+8 d 2900\npoke fl+24 d -420\npoke fl+16 d {el0 + 160:.0f}\n"       # two kilometres out on the approach to 26
SCEN["carry_on"] = start(0, 0, 0, 1) + "takeoff 21 262.7 3000\n" + AIM + land(0, 0, 1) + RESULT + \
    "wait 30\npress A\nuntil g_state 4 == 2 60\nuntil g_started 1 == 0 1\nwait 60\nshot again\nhold A\nuntil ct+12 f > 0.9 300\nuntil fl+140 f > 10 900\nrel\n"
SCEN["missed_hoop"] = start(1, 1, 0, 1) + "takeoff 28 262.7 3000\npoke fl+8 d -1700\npoke fl+24 d 700\n" + \
    f"poke fl+16 d {el0 + 259:.0f}\ngoto -2180 1500 {el0 + 259:.0f} 60 44 4000\nuntil gate 4 == 2 60\nuntil missed 4 == 1 1\nshot next\n"
# wheels left up: the warning must come on in time, and the page must not call it a good landing
SCEN["gear_up"] = start(2, 6, 0, 1) + "press Y+RIGHT\nuntil ct+20 1 == 0 5\nuntil fl+168 f < 118 3000\nwait 30\nuntil warn 4 != 0 60\npeek warn s warning\nshot warn\n" + \
    land(6, 0, 1) + RESULT + "until result+48 1 == 1 1\nuntil result+4 4 < 2 1\n"
SCEN["glider_touch"] = start(4, 3, 0, 3, wx=2) + """wait 30
touch 130 175
until ct+22 1 == 1 5
touch 235 140
until ct+22 1 == 0 5
touch 235 180
until ct+22 1 == 1 5
press Y+LEFT
until ct+22 1 == 0 5
hold DOWN
until fl+168 f > 60 3000
rel
touch 80 145
until fl+204 1 == 0 5
shot released
"""

# Realistic.  Trimmed for the approach it has to stay near that speed with nobody at the controls, and Y with L / R turns the wheel;
# the winch must not stall a glider that is held right back, as the tips say to do; and the test pilot has to land all sorts of types
SCEN["real_trim"] = start(2, 1, 0, 1, assist=0) + "until fl+140 f > 27 1\nnever fl+140 f < 27 400\nuntil fl+140 f < 41 1\npeek fl+140 f ias\nhold Y+R\nwait 90\nshot wheel\nrel\nwait 200\nuntil fl+140 f < 32 1\n" \
    "peek fl+140 f slower\nhold Y+L\nwait 200\nrel\nwait 250\nuntil fl+140 f > 37 1\npeek fl+140 f faster\nuntil fl+200 4 == 0 1\n"
SCEN["real_winch"] = start(4, 3, 0, 3, assist=0) + "wait 60\nhold DOWN\nuntil fl+204 1 == 0 4000\nrel\npeek fl+168 f agl\nuntil fl+168 f > 230 1\nwait 600\npeek fl+140 f ias\nuntil fl+140 f > 18 1\nuntil fl+200 4 == 0 1\n"
for i in range(len(NAMES)):
    SCEN[f"real_{NAMES[i]}"] = final(i, *JETS.get(i, (0, 3 if i == 3 else 1)), assist=0) + "until fl+200 4 == 0 1\n"


# Dogfight (Easy): the test pilot has to shoot down at least half of the raiders without being shot down or flying into anything
FIGHT = start(5, 6, 0, 1, 1, 1, 2)
SCEN["fight_easy"] = FIGHT + "fight 14000\nuntil fight 4 > 4 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+24 f damage\npeek dbgFps 4 fps\n"
for i in (11, 13, 14):                                      # and so must the other fighters be able to
    SCEN[f"fight_{NAMES[i]}"] = start(5, i, 0, 1, 1, 1, 2) + "until setup+4 4 == %d 1\nfight 14000\nuntil fight 4 > 2 1\nuntil fl+200 4 == 0 1\nshot fight\npeek fight 4 down\npeek fight+24 f damage\npeek dbgFps 4 fps\n" % i
# Straight and level in front of three fighters, already badly damaged: that has to end in a parachute
# (every start time gives another fight: most end within 75 s, a few take longer)
SCEN["fight_shot_down"] = FIGHT + "poke fight+8 4 4\nwait 600\npoke fight+24 f 85\nuntil fight+36 f > 0 9000\nshot falling\nuntil g_state 4 == 4 1200\nuntil fl+200 4 == 8 1\nwait 40\nshot result\n"
SCEN["fight_won"] = FIGHT + "poke fight+8 4 5\npoke fight 4 10\npoke fight+16 4 300\npoke fight+20 4 60\nuntil fight+33 1 == 1 60\nuntil g_state 4 == 4 900\nuntil result+4 4 == 3 1\nwait 40\nshot result\n"


def pose(x, z, alt, hdg, speed):                            # put the aircraft somewhere, level
    import math
    fx, fz = math.sin(math.radians(hdg)), -math.cos(math.radians(hdg))
    s = f"poke dbgHold 4 1\nwait 3\npoke fl+8 d {x}\npoke fl+24 d {z}\npoke fl+16 d {alt}\n"
    for o, v in zip(range(32, 80, 4), (fx, 0, fz, -fz, 0, fx, 0, 1, 0, fx * speed, 0, fz * speed)):
        s += f"poke fl+{o} f {v:.4f}\n"
    return s + "poke ct+20 1 0\npoke ct+12 f 0.75\npoke g_started 1 1\npoke dbgHold 4 0\n"


# Easy: L and R held together let the D-pad roll and loop any aircraft, and it levels itself afterwards.  Not close to the ground, though
def stunts(ac, alt, speed):
    s = start(0, ac, 0, 1) + pose(0, 3000, alt, 90, speed) + "wait 30\n"
    for key, what in (("DOWN", "loop"), ("RIGHT", "roll"), ("LEFT", "roll")):
        s += f"hold L+R+{key}\nuntil fl+60 f < -0.9 2400\nshot {what}\nuntil fl+60 f > 0.9 2400\nrel\nwait 200\nuntil fl+60 f > 0.97 1\nuntil fl+200 4 == 0 1\npeek fl+168 f agl\n"
    return s + "peek dbgFps 4 fps\n"
for n, ac, alt, speed in (("c152", 1, 700, 45), ("ask21", 3, 800, 28), ("spitfire", 6, 900, 110), ("b747", 10, 3200, 140)):
    SCEN[f"stunts_{n}"] = stunts(ac, alt, speed)
SCEN["stunts_low"] = start(0, 1, 0, 1) + "takeoff 28 262.7 3000\nhold L+R+RIGHT\nwait 30\nuntil ct+29 1 == 0 1\nshot too_low\nnever fl+60 f < 0.5 240\nrel\nuntil fl+200 4 == 0 1\n"


# The title screen left alone: the picture for three seconds, then scene after scene, that nobody crashes in, and the picture never comes back;
# and START works at any moment, with the plan as it was.  (In parts, each beginning at another scene, so that they can run side by side.)
SCENES = 18                                                  # (luck: the seed for their light and weather; left alone, it comes from the clock)
def demo(i):
    return f"until scene 4 == {i} 1500\nuntil titleAt 4 == 0 400\n"
PLAN = "press START\nuntil g_state 4 == 1 900\nuntil landDark 4 == 0 1\nuntil scene 4 == -1 1\nuntil setup+4 4 == 1 1\nuntil setup+16 4 == 1 1\nuntil fl+200 4 == 0 1\n"
for part in range(SCENES // 3):
    SCEN[f"title_demo{part + 1}"] = f"wait 60\npoke turn 4 {part * 3}\npoke luck 4 {part + 1}\n" + "".join(
        demo(i % SCENES) + f"until titleScene 1 == 1 1\nnever fl+200 4 != 0 240\nuntil dbgFps 4 > 57 1\nshot scene{i % SCENES}\nuntil small 4 == 10 1\nnever fl+200 4 != 0 240\nuntil dbgFps 4 > 57 1\n"
        for i in range(part * 3, part * 3 + 4)) + PLAN
SCEN["title_start"] = "wait 60\nuntil titleAt 4 == 1 200\npoke turn 4 4\n" + demo(4) + "wait 200\n" + PLAN + "wait 30\nshot menu\npress START\nuntil g_state 4 == 2 900\ntakeoff 28 262.7 3000\nuntil fl+200 4 == 0 1\npeek dbgFps 4 fps\n"
# From the menu back to the title screen, with B and by touch, and the flight plan is still the player's own afterwards, whatever weather the scenes had
SCEN["title_back"] = "wait 60\npress START\nuntil g_state 4 == 1 900\npoke setup+20 4 3\npoke setup+16 4 2\nwait 30\nshot menu\npress B\nuntil g_state 4 == 0 200\nuntil titleScene 1 == 0 1\nshot title\npoke turn 4 4\npoke luck 4 9\n" + demo(4) + \
    "wait 200\nshot scene\nuntil small 4 == 10 1\npress START\nuntil g_state 4 == 1 900\nuntil setup+20 4 == 3 1\nuntil setup+16 4 == 2 1\nuntil landDark 4 == 0 1\nwait 30\nshot menu2\n" \
    "touch 100 9\nuntil g_state 4 == 0 200\nwait 60\nshot title2\npress START\nuntil g_state 4 == 1 900\nuntil setup+20 4 == 3 1\npoke setup+20 4 0\npoke setup+16 4 1\nwait 20\npress START\nuntil g_state 4 == 2 900\ntakeoff 28 262.7 3000\nuntil fl+200 4 == 0 1\n"
SCEN["title_loading"] = "wait 60\nuntil titleAt 4 == 2 1500\n" + PLAN
# The aircraft parked on the grass at Shobdon are solid, but only where they stand
for n, x, z, h, hit in (("parked_hit", 118, -127, 1.6, 6), ("parked_beside", 138, -107, 1.6, 0), ("parked_over", 118, -127, 8, 0)):
    y = F[0]["p"][0] + F[0]["p"][1] * (x - F[0]["x"]) + F[0]["p"][2] * (z - F[0]["z"]) + h
    SCEN[n] = start(0, 1, 0, 1) + f"takeoff 28 262.7 3000\nwait 120\npoke fl+8 d {x}\npoke fl+24 d {z}\npoke fl+16 d {y:.2f}\nwait 16\nuntil fl+200 4 == {hit} 1\n"
# The program must leave room for a good 1.9 MB of scenery (worldStart in source/world.c): every kilobyte it grows by comes out of that
SCEN["memory"] = "wait 60\nuntil g_state 4 == 0 900\npeek ringSize 4 ring\nuntil ringSize 4 > 1950000 1\n"

# Poor weather: the test pilot lands in mist, under low cloud and in rain; and up through the solid layer into the sunshine
for n, wx in (("mist", 5), ("low_cloud", 6), ("rain", 7)):
    SCEN[f"weather_{n}"] = final(1, wx=wx) + "until result+4 4 > 0 1\n"
# Paused, nothing in the picture may move; and the rain must be there from the tower too
SCEN["weather_paused"] = start(0, 1, 0, 1, wx=7) + "takeoff 28 262.7 3000\nwait 200\nshot chase\npress X\nwait 90\nshot tower\npress START\nuntil g_state 4 == 3 30\nwait 20\nshot paused_a\nwait 50\nshot paused_b\n"
SCEN["weather_on_top"] = start(0, 1, 0, 1, wx=6) + pose(0, 3000, 1250, 90, 45) + "wait 200\nshot top\npeek dbgFps 4 fps\nuntil fl+200 4 == 0 1\n" + \
    pose(0, 3000, 300, 90, 45) + "wait 200\nshot below\nuntil fl+200 4 == 0 1\n"

# The other fighting missions.  fight: +33 over, +48 lost, +52 hangars left, +56 damage to the Dakota, +60 score
OVER = "until g_state 4 == 4 1500\nwait 40\nshot result\npeek result+8 4 points\n"
def fight(m):
    return start(m, 6, 0, 1, 1, 1, 2)
FOE = 132                                                  # bytes of a raider in combat.c
SCEN["defend"] = fight(6) + "fight 9000\nuntil fight 4 > 0 1\nuntil fight+52 4 > 1 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+52 4 hangars\n"
SCEN["defend_lost"] = fight(6) + "poke fight+52 4 1\nuntil fight+48 1 == 1 12000\nwait 60\nshot bombed\n" + OVER + "until result+4 4 == 0 1\n"
SCEN["defend_won"] = fight(6) + "poke fight+8 4 4\npoke fight 4 10\nuntil fight+33 1 == 1 60\nuntil fight+48 1 == 0 1\n" + OVER + "until result+4 4 == 3 1\n"
SCEN["escort"] = fight(7) + "fight 5000\nuntil fight 4 > 0 1\nuntil fight+56 f < 60 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+56 f dakota\n"
SCEN["escort_home"] = fight(7) + "poke pal+4 f 2600\npoke pal+12 f 0\nuntil fight+33 1 == 1 600\nuntil fight+48 1 == 0 1\n" + OVER + "until result+4 4 > 0 1\n"
SCEN["escort_lost"] = fight(7) + "poke fight+56 f 98\nuntil foe 1 == 1 1200\n" + "poke foe+121 1 1\nwait 150\n" * 8 + "until fight+48 1 == 1 9000\nwait 200\nshot falling\n" + OVER + "until result+4 4 == 0 1\n"       # (+121: it is after the Dakota; left to itself it may choose us)
# (put back at a height where the raiders can follow: left in a shallow dive it skims the ground, out of their reach, for ever.
# And whoever is left goes home: a lone bomber would just fly on, and no more fighters would come)
SCEN["raids"] = fight(8) + "fight 5000\nuntil fight+60 4 > 0 1\npoke fl+16 d 900\npoke fl+224 f 0\npoke fight+24 f 97\npoke fight+8 4 8\n" + "".join(f"poke foe+{i * FOE} 1 0\n" for i in range(4)) + "until fight+36 f > 0 9000\nuntil fl+200 4 == 8 1500\n" + OVER + "peek fight+60 4 score\npeek fight+64 4 best\n"
# The crew of a bomber that is shot down jump; B follows them
SCEN["parachutes"] = FIGHT + "until foe 1 == 1 600\npoke foe+80 f 1\nfight 3000\nuntil fight 4 > 0 1\nhold B\nwait 120\nshot down\nrel\nwait 30\nuntil g_state 4 == 2 1\n"

# Other traffic.  A pilot is 144 bytes: x, y, z at +28, heading +40, what it is doing +100 (0 hold, 1 line up, 2 roll, 3 climb, 4 cruise, 5 circuit, 6 final, 7 down, 8 vacate, 9 taxi), next gate +101,
# landings to come +102, speed +108, height +112.  tests/traffic_test.c watches them for whole hours, at every airfield
def inbound(i, field, dist, v=33, ac=None):                 # number i comes in to land
    a, b, el = end(field, 1)
    L = math.hypot(b[0] - a[0], b[1] - a[1])
    dx, dz = (b[0] - a[0]) / L, (b[1] - a[1]) / L
    at = {1: "1 1", 20: "f 0", 28: f"f {a[0] - dx * dist:.1f}", 36: f"f {a[1] - dz * dist:.1f}", 40: f"f {math.atan2(dx, -dz):.4f}", 44: "f 0", 100: "1 6", 102: "1 1", 108: f"f {v}",
          112: f"f {el + (dist + (300 if v > 50 else 130)) * 0.056 + 1:.1f}"}
    at[0] = at.pop(1)
    return "poke dbgHold 4 1\nwait 3\n" + "".join(f"poke pilot+{i * 144 + o} {w}\n" for o, w in at.items()) + "poke dbgHold 4 0\n"


def beside(field, off, t=60):                               # standing in the grass, out of everybody's way
    a, b, el = end(field, 1)
    L = math.hypot(b[0] - a[0], b[1] - a[1])
    dx, dz = (b[0] - a[0]) / L, (b[1] - a[1]) / L
    return pose(a[0] + dx * t - dz * off, a[1] + dz * t + dx * off, el + 1.5, math.degrees(math.atan2(dx, -dz)) + (62 if off < 0 else -62), 0) + "poke ct+12 f 0\npoke g_started 1 0\n"


# goes round again for somebody on the runway; lands if there is nobody, and taxis back; does not hit an aircraft that waits; flying into one ends the flight
SCEN["traffic_go_around"] = start(0, 1, 0, 1, wx=1) + "until nq 4 > 0 600\n" + inbound(1, 0, 1300) + "until pilot+244 1 == 5 2400\nuntil pilot+245 1 == 0 1\nuntil fl+200 4 == 0 1\nwait 300\nshot over\nuntil g_started 1 == 0 1\n"
for n, f, off, i, v in (("shobdon", 0, -60, 1, 33), ("welshpool", 1, -60, 1, 33), ("birmingham", 8, 140, 0, 70)):
    SCEN["traffic_land_" + n] = start(0, 1, f, 1) + beside(f, off) + ("until pilot 1 == 1 1\nuntil pilot+1 1 > 7 1\n" if v > 50 else "") + inbound(i, f, 1100, v) + \
        f"until pilot+{i * 144 + 100} 1 == 7 2700\nshot down\nuntil pilot+{i * 144 + 100} 1 == 8 2400\nuntil pilot+{i * 144 + 100} 1 == 9 600\nshot taxi\nuntil fl+200 4 == 0 1\npeek dbgFps 4 fps\n"
# an airliner's model comes from the card in the middle of a flight, as Birmingham gets near; its memory is free again in the flight plan, and for a jet of our own
SCEN["traffic_jet"] = start(0, 1, 0, 1) + "until pilot+1 1 < 7 1\n" + pose(77202 - 7000, -23720, 500, 90, 50) + "until pilot+1 1 > 7 3000\nuntil pilot 1 == 1 1200\nuntil fl+200 4 == 0 1\npeek dbgFps 4 fps\npress START\nuntil g_state 4 == 3 30\n" \
    "touch 128 175\nwait 5\ntouch 128 175\nuntil g_state 4 == 1 900\nwait 60\npoke setup+4 4 9\npoke setup+8 4 8\npoke setup+12 4 1\npress START\nuntil g_state 4 == 2 900\nwait 200\nshot ours\nuntil pilot 1 == 1 1\nuntil pilot+1 1 == 8 1\nuntil fl+200 4 == 0 1\n"
# the one that waits beside the runway leaves for another airfield when the player is out of the way
SCEN["traffic_leaves"] = start(0, 1, 1, 1) + "until pilot+388 1 == 0 1\nuntil pilot+391 1 != 1 1\n" + beside(1, -60) + "until pilot+388 1 == 1 6000\nuntil pilot+388 1 == 2 1200\nshot roll\nuntil pilot+388 1 == 3 1800\nuntil pilot+388 1 == 4 3000\nuntil pilot+390 1 == 1 1\n"
SCEN["traffic_collision"] = start(0, 1, 0, 1, wx=1) + pose(-596, 3061, 401, 90, 41).replace("poke dbgHold 4 0\n", "poke pilot+144 1 1\npoke pilot+172 f -568\npoke pilot+180 f 3061\npoke pilot+256 f 401\n"
    "poke pilot+164 f 0\npoke pilot+184 f -1.5708\npoke pilot+188 f 0\npoke pilot+244 1 5\npoke pilot+245 1 3\npoke dbgHold 4 0\n") + "until fl+200 4 == 9 60\nwait 30\nshot bang\nuntil g_state 4 == 4 600\nwait 40\nshot result\n"

# Stars: the best result of each mission counts, for each way of handling, and it is still there after the console has been off.  One byte for a mission, two bits for a handling level
SCEN["stars"] = [
    "wait 60\nuntil medals+2 1 == 0 1\n" + final(1) + "until result+4 4 > 0 1\nuntil medals+2 1 > 15 1\nuntil medals+2 1 < 64 1\nuntil result+73 1 == 1 1\nshot best\n" + "wait 100\nuntil saveJob 1 == 0 60\nuntil failed 1 == 0 1\n",
    "wait 100\nuntil medals+2 1 > 15 1\npoke medals+2 1 63\n" + final(1) + "until medals+2 1 == 63 1\nuntil result+73 1 == 0 1\nshot no_better\n" + "wait 100\nuntil saveJob 1 == 0 60\nuntil failed 1 == 0 1\n",
    "wait 100\nuntil medals+2 1 == 63 1\npress A\nuntil g_state 4 == 1 900\nwait 30\nshot plan\npress X\nuntil page 4 == 7 5\npress X\nuntil page 4 == 9 5\nshot page\npress B\nuntil page 4 == 7 5\ntouch 40 180\nuntil page 4 == 9 5\npress B\npress B\nuntil page 4 == 0 5\n"]
# Seasons: by the date, or as chosen, also in the middle of a flight; and that is saved
for when, n in (("2026 2 28", 3), ("2026 3 1", 0), ("2026 5 31", 0), ("2026 6 1", 1), ("2026 8 31", 1), ("2026 9 1", 2), ("2026 11 30", 2), ("2026 12 1", 3)):
    SCEN["season_" + when.replace(" ", "_")] = f"clock {when} 12 0\nwait 100\nuntil season 4 == {n} 1\n"
SCEN["season_choice"] = [
    "clock 2026 6 15 12 0\n" + start(0, 1, 0, 1, wx=7) + "wait 60\nuntil season 4 == 1 1\nshot summer\npress START\nuntil g_state 4 == 3 30\ntouch 128 115\nuntil page 4 == 2 5\n" + "touch 200 93\nwait 3\n" * 4 +
    "until optSeason 1 == 4 5\nuntil season 4 == 3 20\npress B\nwait 5\ntouch 128 55\nuntil g_state 4 == 2 60\nwait 60\nshot winter\nuntil fl+200 4 == 0 1\npress START\nuntil g_state 4 == 3 30\npress DOWN\n" + "wait 100\nuntil saveJob 1 == 0 60\nuntil failed 1 == 0 1\n",
    "clock 2026 6 15 12 0\nwait 100\nuntil optSeason 1 == 4 1\nuntil season 4 == 3 1\n"]
SCEN["season_snow"] = "clock 2026 1 14 12 0\n" + start(0, 1, 0, 1, wx=7) + "takeoff 28 262.7 3000\nwait 200\nshot snow\npeek dbgFps 4 fps\n"

# Sightseeing: photograph Croft Castle, go home, land, look at the album
SCEN["photo"] = start(9, 1, 0, 1, wx=0) + "press X\npress X\n" + pose(4949, -4300, 420, 0, 40) + "wait 60\nhold Y\nwait 40\nshot lens\nhold Y+A\nwait 6\nrel\nuntil album 1 == 3 1\nwait 60\nshot taken\npress Y+RIGHT\nwait 30\nuntil album 1 == 3 1\n" + \
    pose(2600, -120, 280, 262.7, 36) + land(1, 0, 1) + RESULT + "until result+8 4 == 30 1\n"
SCEN["photo_far"] = start(9, 1, 0, 1, wx=0) + pose(4949, 0, 600, 0, 40) + "wait 30\nhold Y\nwait 40\nhold Y+A\nwait 6\nrel\nuntil album 1 == 0 1\nuntil result+4 4 == 0 1\n"

# what Y does: not for a quick combination, but as soon as it is held; it takes the place of the message, says what the keys really do, and goes again
HB = {n.strip(): i for i, n in enumerate(open(ROOT + "/source/ui.h").read().split("enum { HB_SPEED")[1].split("}")[0].split(","))}        # the text boxes by name
KEYS, MSG, RADIO = (f"until hshown+{HB[n]} 1" for n in ("HB_KEYS", "HB_MSG", "HB_RADIO"))
SHOWN = (KEYS + " == 1 {}\n" + MSG + " == 0 1\n" + RADIO + " == 0 1\n").format
GONE = KEYS + " == 0 10\n" + MSG + " == 1 60\n"
SCEN["y_menu"] = start(3, 6, 0, 1).replace("press X\npress X\n", "") + "wait 60\n" + KEYS + " == 0 1\npress Y+DOWN 6\n" + KEYS + " == 0 1\nuntil ct+16 4 == 1 1\nhold Y\n" + SHOWN(20) + \
    "wait 5\nshot ground\nrel\n" + GONE + "takeoff 43 262.7 3000\nwait 60\nshot asked\nhold Y\n" + SHOWN(20) + "wait 5\nshot asks\nhold Y+RIGHT\nwait 6\nuntil ct+20 1 == 0 1\nshot pressed\n" + \
    "hold Y\nwait 30\nshot lower\nhold Y+START\nuntil g_state 4 == 3 30\n" + KEYS + " == 0 1\nrel\nwait 10\npoke ct+12 f 0.8\npress B 12\nuntil g_state 4 == 2 30\nuntil ct+12 f > 0.79 1\n" + GONE + \
    "press SELECT\nwait 60\nhold Y\n" + SHOWN(20) + "hold Y+B\nwait 4\nshot map\nuntil mapZoom 4 == 3 5\nrel\n" + GONE
SCEN["y_menu_fight"] = start(5, 6, 0, 1) + "wait 700\nhold Y+UP\n" + SHOWN(20) + "until ct+12 f > 0.95 120\nhold Y+DOWN\nwait 50\nuntil ct+12 f < 0.6 1\nshot less\npeek dbgFps 4 fps\npeek dbgT+36 4 us\nrel\n" + KEYS + " == 0 10\n" + \
    "press START\nuntil g_state 4 == 3 30\npoke fight+16 4 0\npress A 20\nuntil g_state 4 == 2 30\nuntil fight+16 4 == 0 1\nhold A\nuntil fight+16 4 > 0 60\nrel\n"


# ---- the engine stops: fl+245 is Flight.dead
DEAD = "fl+245 1"
SCEN["engine"] = start(10, 1, 0, 1).replace("press START\n", "poke lot 4 7\npress START\n", 1) + f"until {DEAD} == 1 900\nuntil g_started 1 == 1 1\nwait 100\nshot mayday\nuntil fl+168 f < 60 14000\nshot low\n" \
    "until g_state 4 == 4 6000\nuntil lot 4 == 0 1\nwait 60\nshot over\n"
SCEN["engine_jet"] = start(10, 9, 8, 1) + f"until {DEAD} == 1 900\nwait 500\nshot glide\nuntil fl+200 4 == 0 1\npeek fl+168 f agl\n"
CLOSE = f"poke fl+8 d 1320\npoke fl+24 d -210\npoke fl+16 d {el0 + 105:.0f}\npoke {DEAD} 1\n"            # high on the approach to 26, near enough to glide in
SCEN["engine_runway"] = start(2, 1, 0, 1) + "wait 60\n" + CLOSE + "wait 60\nshot glide\n" + land(1, 0, 1) + RESULT + "until result+32 1 == 1 1\nuntil logbook+12 2 == 1 1\nuntil logbook+194 2 == 1 1\npeek logbook+14 1 best\n"
SCEN["engine_mended"] = start(0, 1, 0, 1) + "takeoff 28 262.7 3000\n" + CLOSE + land(1, 0, 1) + RESULT + f"until {DEAD} == 1 1\nwait 30\npress A\nuntil g_state 4 == 2 60\nuntil {DEAD} == 0 1\nwait 30\nshot mended\nhold A\nuntil fl+140 f > 10 900\nrel\n"
SCEN["engine_option"] = "wait 60\npoke optFail 1 1\n" + start(0, 1, 0, 1) + f"until failT f > 29 1\nuntil failT f < 901 1\npoke failT f 1\ntakeoff 28 262.7 3000\nuntil {DEAD} == 0 1\nuntil {DEAD} == 1 3000\nuntil fl+168 f > 119 1\n"
SCEN["engine_never"] = start(0, 1, 0, 1) + f"until failT f == 0 1\npoke failT f 1\ntakeoff 28 262.7 3000\nnever {DEAD} == 1 2600\nuntil fl+168 f > 125 1\n"        # (off: even one that was due does not come)


# ---- the card: a list is one console switched off and on again, always with the same card.  A function is something that happens to the card in between.
def slots(card):
    """Where the two copies are in the image of the card, the later one first."""
    import mmap
    with open(card, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        at, out = -1, []
        while (at := m.find(b"SHB1", at + 1)) >= 0:
            seq, seal, h = *struct.unpack_from("<2I", m, at + 4), 2166136261
            for w in struct.unpack_from("<253I", m, at + 12):
                h = (h ^ w) * 16777619 & 0xFFFFFFFF
            if seal == h ^ (seq * 2654435761 & 0xFFFFFFFF):         # (the program is on the card as well, and knows the word)
                out.append((seq, at))
    return sorted(out, reverse=True)


def spoil(n):
    def f(card):
        s = slots(card)
        if len(s) != 2:
            return f"{len(s)} copies on the card"
        with open(card, "r+b") as c:
            for _, at in s[:n]:
                c.seek(at + 300)
                c.write(b"\x55\xAA" * 20)
    return f


def has(**k):
    where = dict(ac="setup+4 4", sky="setup+16 4", invert="setup+28 4", now="setup+32 4", radio="optRadio 1", tips="optTips 1", fail="optFail 1", look="view 4", album3="album+3 1", album7="album+7 1",
                 raids="fight+64 4", landings="logbook+12 2", there="logbook+194 2", mission="setup 4", field="setup+8 4")
    return "wait 100\nuntil saveFile 4 != 0 1\n" + "".join(f"until {where[n]} == {v} 1\n" for n, v in k.items())


ALL = dict(invert=1, radio=0, tips=0, fail=1, album3=2, album7=3, raids=1234, landings=1, there=1, look=2)
SAVED = "wait 100\nuntil saveJob 1 == 0 60\nuntil failed 1 == 0 1\n"
MENU_ = "press A\nuntil g_state 4 == 1 900\n"
SCEN["save"] = [
    final(1) + "poke optRadio 1 0\npoke optTips 1 0\npoke optFail 1 1\npoke setup+28 4 1\npoke album+3 1 2\npoke album+7 1 3\npoke fight+64 4 1234\n" + SAVED,       # on the result page
    has(ac=1, mission=2, **ALL) + MENU_ + "wait 60\npress DOWN\npress DOWN\npress RIGHT\nuntil setup+4 4 == 2 5\npress B\nuntil g_state 4 == 0 200\nwait 40\n",        # changed, and straight back to the title
    has(ac=2, mission=2, **ALL) + "wait 1200\n" + MENU_ + "until setup+4 4 == 2 1\n" + SAVED,          # (the scenes on the title screen have their own aircraft)
    spoil(1), has(ac=1, **ALL) + MENU_ + "poke setup+4 4 3\n" + SAVED,                                     # the later copy is damaged: back to the one before
    has(ac=3, **ALL) + MENU_ + "poke setup+4 4 4\n" + SAVED,
    spoil(2), has(ac=1, invert=0, radio=1, tips=1, fail=0, album3=0, raids=0, landings=0, there=0, look=0) + MENU_ + "poke setup+4 4 5\n" + SAVED,          # both: as new, and it goes on from there
    has(ac=5, radio=1)]
SCEN["save_flight"] = [                                     # a picture counts at once, even if the console is switched off in the middle of the flight
    start(9, 1, 0, 1, wx=0) + "press X\npress X\n" + pose(4949, -4300, 420, 0, 40) + "wait 60\nhold Y\nwait 40\nhold Y+A\nwait 6\nrel\nuntil album 1 > 0 60\n" + "wait 60\nuntil saveJob 1 != 1 60\n",
    "wait 100\nuntil album 1 > 0 1\nuntil setup 4 == 9 1\n"]
SCEN["save_nonsense"] = [                                   # whatever is in the file, the plan has to be one that can be flown
    "wait 60\n" + MENU_ + "poke setup+4 4 9\npoke setup+8 4 3\npoke setup+12 4 5\npoke setup 4 4\n" + SAVED,
    "wait 100\nuntil setup+4 4 == 3 1\n" + MENU_ + "wait 30\nshot plan\npress START\nuntil g_state 4 == 2 900\nwait 60\nuntil fl+200 4 == 0 1\n"]
# Back to the launcher from everywhere: both processors have to get there
def leave(at): return emulator.LAUNCHER + at + emulator.QUIT


SCEN["quit_title"] = leave("wait 100\n")
SCEN["quit_scene"] = leave("wait 900\n")
SCEN["quit_start"] = leave("wait 1\n")                      # before there is anything to be seen
SCEN["quit_loading"] = leave(start(1, 6, 0, 1).rsplit("until", 1)[0] + "wait 25\n")
SCEN["quit_flight"] = leave(start(0, 11, 0, 1) + pose(9000, 2000, 700, 40, 230) + "wait 200\n")
SCEN["quit_pause"] = leave(start(0, 1, 0, 1) + "wait 30\npress START\nuntil g_state 4 == 3 60\n")
SCEN["quit_result"] = leave(final(1) + "wait 30\n")
SCEN["quit_save"] = [x for k, n in enumerate((0, 20, 31, 45, 60, 62, 64, 75)) for x in [        # changed, and off while that is being written, or before
    leave((has(raids=100 + k) if k else "wait 100\n") + MENU_ + f"poke fight+64 4 {101 + k}\nwait {n}\n")]] + [has(raids=108)]
# Weapons.  Each of them once at a raider straight ahead (or behind, or below), from an aircraft without guns of its own
ARM = {n: i for i, n in enumerate("none guns cannon rocket homing swarm bomb mine laser plasma tesla freeze hole".split())}


def armed(ac, *load, mission=5, **k):
    return start(mission, ac, 0, 1, **k).replace("wait 60\n", "wait 60\n" + "".join(f"poke racks+{ac * 4 + i} 1 {ARM[load[i]] if i < len(load) else 0}\n" for i in range(4)), 1)


def ahead(dist, below=0, kind=1, speed=60):                 # everybody in place: the raider `dist` metres ahead, flying the same way
    p = pose(0, 3000, 900, 0, speed).replace("poke dbgHold 4 0\n", "")
    return "until foe 1 == 1 900\n" + p + f"poke foe+2 1 {kind}\npoke foe+4 f 0\npoke foe+8 f {900 - below}\npoke foe+12 f {3000 - dist}\npoke foe+16 f 0\npoke foe+20 f 0\npoke foe+24 f 0\npoke foe+28 f {speed}\npoke foe+80 f {32 if kind else 15}\npoke dbgHold 4 0\nwait 2\n"


NEXT, LAST = ("hold Y\nwait 3\nhold Y+" + k + "\nwait 3\nhold Y\nwait 3\nrel\nwait 12\n" for k in "AB")
for w, ac, d, below, n, *kind in (("guns", 1, 250, 0, 400), ("cannon", 2, 250, 0, 300), ("rocket", 0, 250, 0, 300), ("homing", 3, 500, 0, 700, 0), ("swarm", 4, 400, 0, 400), ("laser", 12, 300, 0, 300),
                           ("plasma", 7, 200, 0, 300), ("tesla", 8, 200, 0, 300), ("hole", 9, 420, 0, 500)):
    SCEN["arms_" + w] = armed(ac, w) + ahead(d, below, *kind) + f"hold A\nuntil fight 4 == 1 {n}\nrel\n"
SCEN["arms_bomb"] = armed(10, "bomb") + ahead(8, 70, speed=80) + "hold A\nwait 20\nrel\nuntil fight 4 == 1 400\n"
SCEN["arms_mine"] = armed(13, "mine") + NEXT + ahead(-160, 0, 0, 70) + "hold A\nwait 5\nrel\nuntil foe+80 f < 10 400\n"
SCEN["arms_freeze"] = armed(1, "freeze") + ahead(300) + "hold A\nuntil foe+128 f > 4 60\nwait 100\nuntil foe+28 f < 45 1\nrel\nuntil left_+44 f < 90 1\nuntil left_+44 f > 99 900\n"
# Changing weapons, with buttons and on the touch screen: around in both directions, and nothing goes off by it.  When the last round has gone the next weapon takes over, but waits for A
SCEN["arms_swap"] = armed(14, "rocket", "laser") + "until nown 1 == 3 1\nuntil at_ 1 == 0 1\n" + NEXT + "until at_ 1 == 1 1\n" + NEXT + "until at_ 1 == 2 1\n" + NEXT + "until at_ 1 == 0 1\n" + LAST + "until at_ 1 == 2 1\n" + \
    "touch 78 175\nwait 10\nuntil at_ 1 == 1 1\ntouch 78 145\nwait 10\nuntil at_ 1 == 2 1\nuntil fight+16 4 == 0 1\nuntil ct+16 4 == 0 1\nshot label\n" + LAST + \
    "poke left_+12 f 1\nhold A\nwait 60\nuntil at_ 1 == 2 1\nuntil fight+16 4 == 1 1\nuntil left_+32 f > 99 1\nrel\nwait 5\nhold A\nuntil left_+32 f < 90 60\nrel\n"
# The weight: it is in the aircraft, and goes with the rounds; only the guns stay for the next raid's refill
SCEN["arms_weight"] = armed(4, "rocket", "guns") + "until fl+248 f == 190 1\n" + ahead(1500) + "hold A\nwait 240\nrel\nuntil left_+12 f == 0 1\nuntil fl+248 f == 106 1\nshot after\n"
SCEN["arms_dry"] = armed(3, "homing") + "until foe 1 == 1 900\nwait 30\npoke left_+16 f 1\nhold A\nwait 30\nuntil left_+16 f == 0 1\nrel\nwait 300\nshot tip\nuntil left_+16 f == 2 300\n"          # nothing left at all: more arrive
SCEN["arms_empty"] = armed(1) + "until nown 1 == 0 1\nwait 60\nhold A\nwait 120\nrel\n" + NEXT + "until fight+16 4 == 0 1\nuntil fl+200 4 == 0 1\nshot tip\n"
# The page: a Cessna carries 200 kg.  Whatever is too heavy is passed over, and what was chosen is still there after the console has been off
SCEN["arms_page"] = [
    "wait 60\npoke setup 4 5\npoke setup+4 4 1\npoke setup+28 4 1\n" + MENU_ + "wait 30\n" + "press DOWN\n" * 4 + "press A\nuntil page 4 == 10 5\nshot page\n"
    "press DOWN\nuntil racks+4 1 == 0 2\npress RIGHT\ntouch 200 85\nwait 2\nuntil racks+5 1 == 8 1\ntouch 200 96\nwait 2\nuntil racks+5 1 == 8 1\npress LEFT\npress DOWN\nuntil racks+4 1 == 0 1\nshot full\n"
    "press B\nuntil page 4 == 0 5\nwait 5\nshot plan\n" + SAVED,
    "wait 100\nuntil racks+4 1 == 0 1\nuntil racks+5 1 == 8 1\nuntil racks+24 1 == 3 1\n"]
# Anything can go to war: whole fights by the test pilot, with what hangs there unless somebody chooses something else
for n, ac, w in (("c42", 0, "guns"), ("glider", 3, "homing"), ("b747", 10, "homing"), ("a320", 9, "swarm"), ("cessna", 1, "rocket")):
    SCEN["fight_any_" + n] = armed(ac, w, *([w] if ac > 3 else [])) + "fight 5000\nuntil fight 4 > 0 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+24 f damage\n"

# The airship.  Its parts are raiders 4 to 11: three gas cells, the hangar, two engines, two guns
def hp(part, n):
    return f"poke foe+{(4 + part) * FOE + 80} f {n}\n"


def beside(dx, dy, dz, speed=50):                           # the airship over the airfield, heading north, and us near it with our nose towards its middle
    h = math.degrees(math.atan2(-dx, dz))
    return pose(dx, 3000 + dz, 900 + dy, h, speed).replace("poke dbgHold 4 0\n", "") + "poke giant+4 f 0\npoke giant+8 f 900\npoke giant+12 f 3000\npoke giant+16 f 0\npoke dbgHold 4 0\nwait 3\n"


SHIP = lambda ac, *load, **k: armed(ac, *load, mission=12, **k) + "until giant 1 == 1 5\n"
SCEN["ship_glider"] = SHIP(3, "homing") + "fight 7000\nuntil fight 4 > 0 1\nuntil fl+200 4 == 0 1\npeek fight 4 cells\npeek fight+24 f damage\npeek fight+60 4 fighters\n"
SCEN["ship_guns"] = SHIP(6) + "wait 60\n" + beside(560, 0, 0, 85) + "hold A\nuntil fight 4 == 1 300\nrel\nuntil fight+20 4 > 40 1\nuntil fl+200 4 == 0 1\nshot burning\n"
SCEN["ship_bomb"] = SHIP(10, "bomb") + "wait 60\n" + beside(0, 75, -345, 80) + "hold A\nwait 20\nrel\nuntil fight 4 > 0 500\n"
for w, d, n in (("rocket", 260, 500), ("swarm", 350, 500), ("laser", 250, 500), ("tesla", 200, 500), ("plasma", 250, 500), ("cannon", 260, 500), ("hole", 250, 700)):
    SCEN["ship_" + w] = SHIP(9, w, w) + "wait 60\n" + beside(d + 150, 0, 0, 90) + hp(1, 45) + f"hold A\neither giant+3 1 > 0 fight 4 > 0 {n}\nrel\n"
# The hangar: it lets fighters go, never more than two at once on Easy, and none any more once it has been wrecked
SCEN["ship_hangar"] = SHIP(6) + "until foe 1 == 1 600\nshot launch\npoke fight+24 f 0\n" + "until foe+%d 1 == 1 1800\npoke fight+24 f 0\nnever foe+%d 1 == 1 1500\n" % (FOE, FOE * 2) + \
    "poke foe 1 0\npoke foe+%d 1 0\n" % FOE + hp(3, 0.5) + "poke fight+24 f 0\n" + beside(500, -19, 4, 85) + "press B\npress B\nhold A\nuntil giant+3 1 == 8 400\nrel\npoke fight+24 f 0\npoke foe 1 0\npoke foe+%d 1 0\n" % FOE + \
    beside(1500, 0, 0) + "never foe 1 == 1 2400\n"
# Without engines it stops.  Its guns fire, and stop when they are gone; flying into it is the end
SCEN["ship_engines"] = SHIP(8, "tesla", "tesla") + "wait 60\n" + beside(420, 0, 0, 95) + "".join(hp(i, 900) for i in range(4)) + "press B\npress B\npress B\nhold A\nuntil giant+3 1 == 112 300\nrel\nuntil giant+24 f < 7 1800\nuntil fight 4 == 0 1\n"
SCEN["ship_shoots"] = SHIP(6) + "wait 60\n" + beside(200, 60, 0) + "until fight+24 f > 0 700\n"
SCEN["ship_collision"] = SHIP(6) + "wait 60\n" + beside(420, 0, 0, 100) + "until looming 1 == 1 300\nshot warning\nuntil fl+200 4 == 9 300\n" + OVER + "until result+4 4 == 0 1\nshot result\n"
SCEN["ship_falls"] = SHIP(9, "tesla", "tesla") + "wait 60\n" + beside(420, 0, 0, 95) + "".join(hp(i, 0.5) for i in range(3)) + "hold A\nuntil fight 4 == 3 100\nrel\n" + pose(2500, 3000, 1600, 90, 130) + "until giant+1 1 == 1 1\nuntil fight+33 1 == 1 1\nwait 400\nshot falling\nuntil giant+2 1 == 1 3000\nshot down\n" + OVER + "until result+4 4 == 3 1\n"

# The King's Cup.  Two whole races, flown with full power from the flag to the line; the first has to be won, and its time is still there
# after the console has been off, for the ghost to fly.
RACE_UP = "hold A\nuntil raceT f > 0 700\n"


def race(ac):
    return start(11, ac, 0, 1).removesuffix("press X\npress X\n") + RACE_UP + f"takeoff {VROT[ac]} 262.7 3000\nshot off\nrace 30000 0 4\nwait 30\nshot lap\nrace 30000 0 8\nwait 30\nshot line\nuntil g_state 4 == 4 900\nwait 60\nshot result\n"


SCEN["race"] = [
    race(1) + "until raceBook+1 1 == 1 1\nuntil raceBook+32 2 > 3600 1\nuntil raceBook+32 2 < 4300 1\nuntil result+4 4 == 3 1\n" + SAVED,
    "wait 100\nuntil raceBook+1 1 == 1 1\nuntil raceBook+32 2 > 3600 1\n" + start(11, 1, 0, 1) + RACE_UP + "wait 60\nuntil ghostV f > 5 1\nshot ghost\n",
    "wait 100\n" + MENU_ + "poke raceBook+30 2 9000\npoke optTips 1 0\n" + SAVED,       # the times of a run have to go up
    "wait 100\nuntil optTips 1 == 0 1\nuntil raceBook 1 == 1 1\nuntil raceBook+1 1 == 0 1\nuntil raceBook+32 2 == 0 1\n"]
SCEN["race_spitfire"] = race(6) + "until raceBook+96 2 > 2200 1\nuntil raceBook+96 2 < 2700 1\n"
for i in (0, 5, 14):                                        # full power before the flag: nothing moves, whatever the engine, the wind or the handling
    SCEN[f"race_flag_{NAMES[i]}"] = start(11, i, 0, 1, wx=4, assist=0) + RACE_UP.replace("raceT f > 0", "raceT f > -0.2") + \
        "until ct+12 f > 0.95 1\nuntil fl+140 f < 13 1\nuntil fl+200 4 == 0 1\nuntil fl+68 f > -0.3 1\nuntil fl+68 f < 0.3 1\nshot flag\nwait 90\nuntil fl+68 f < -1 1\nuntil fl+200 4 == 0 1\n"
SCEN["race_order"] = start(11, 1, 0, 1) + "until raceT f > 0 700\n" + pose(-804, 2564, 245, 90, 50) + "wait 60\nuntil passed 4 == 0 1\n" + \
    pose(0, 0, 200, 262, 50) + "wait 60\nuntil passed 4 == 0 1\n" + pose(-1900, 700, 215, 200, 50) + "wait 60\nuntil passed 4 == 1 1\n" + \
    pose(-804, 2564, 245, 90, 50) + "wait 60\nuntil passed 4 == 2 1\n"          # a hoop flown out of turn does not count
SCEN["race_crash"] = start(11, 6, 0, 1) + "until raceT f > 0 700\n" + pose(-1900, 700, 140, 200, 90) + "hold UP\nuntil g_state 4 == 4 1800\nrel\nuntil fight+40 1 == 1 1\nwait 60\nshot result\nuntil raceBook+1 1 == 0 1\nuntil raceBook+96 2 == 0 1\nuntil result+4 4 == 0 1\n"
# again from the pause menu; after that a flight in which the circuit is busy again
SCEN["race_restart"] = start(11, 5, 0, 1) + RACE_UP + "wait 300\nrel\npress START\nuntil g_state 4 == 3 30\nwait 10\nshot pause\npress DOWN\npress DOWN\npress DOWN\npress A\nuntil armed 1 == 1 5\npress A\nuntil g_state 4 == 2 900\n" + \
    "until raceT f < 0 1\nuntil passed 4 == 0 1\npress START\nwait 5\ntouch 128 175\nwait 5\ntouch 128 175\nuntil g_state 4 == 1 900\nwait 60\npoke setup 4 1\npoke setup+4 4 1\npress START\nuntil g_state 4 == 2 900\nwait 900\nshot circuit\nuntil fl+200 4 == 0 1\n"
SCEN["no_card"] = "wait 60\nuntil saveFile 4 == 0 1\n" + MENU_ + "press X\nuntil page 4 == 7 5\nshot logbook\npress B\npress RIGHT\npress RIGHT\npress A\nuntil page 4 == 2 5\nshot options\npress B\npress B\nuntil g_state 4 == 0 200\nwait 60\n" + MENU_
# how light it is, by the sun over Shobdon and the clocks in Britain: 0 dawn, 1 day, 2 dusk, 3 night
for i, (when, light) in enumerate({"2026 12 27 6 0": 3, "2026 12 27 8 20": 0, "2026 12 27 12 0": 1, "2026 12 27 16 10": 2, "2026 12 27 17 30": 3, "2026 6 21 4 55": 0, "2026 6 21 20 30": 1, "2026 6 21 21 30": 2,
                                   "2026 6 21 0 30": 3, "2026 3 28 18 30": 2, "2026 3 29 18 30": 1, "2026 10 24 16 30": 1, "2026 10 25 16 30": 2, "2028 2 29 12 0": 1}.items()):
    SCEN[f"clock_{i}"] = f"clock {when}\nwait 60\npoke setup+32 4 1\n{MENU_}wait 70\nuntil setup+16 4 == {light} 1\n"


# ---- crashes: fire, or only dust without fuel or speed; a wreck never hangs in the air; and the next flight starts clean
HIT, WRECK = "until fl+200 4 > 0 1800\nrel\n", "until fight+40 1 == %d 1\n"
FALLEN = "until fl+168 f < 0.5 300\nuntil fl+168 f > -3 1\n"
SCEN["crash_fire"] = start(0, 1, 0, 1) + pose(-1500, 900, 250, 90, 60) + "hold UP\n" + HIT + WRECK % 1 + "until npuff 4 > 12 5\nwait 12\nshot fireball\nwait 120\nuntil g_state 4 == 2 1\nshot burning\npeek dbgFps 4 fps\nuntil g_state 4 == 4 200\nwait 100\nuntil npuff 4 > 20 1\nshot result\n" + \
    "press A\nuntil g_state 4 == 2 900\nuntil fight+40 1 == 0 1\nuntil npuff 4 == 0 1\nuntil fl+200 4 == 0 1\nuntil pilot+144 1 == 1 1\nwait 60\nshot again\n"
SCEN["crash_cockpit"] = start(0, 1, 0, 1).replace("press X\npress X\n", "") + pose(-1500, 900, 150, 90, 60) + "hold UP\n" + HIT + "wait 20\nshot outside\n"
SCEN["crash_skip"] = start(0, 1, 0, 1) + pose(-1500, 900, 250, 90, 60) + "hold UP\n" + HIT + "wait 20\npress A\nwait 30\nuntil g_state 4 == 2 1\nwait 30\npress A\nuntil g_state 4 == 4 10\n"     # not in the first second: that may still be the throttle
SCEN["crash_glider"] = start(0, 3, 0, 1) + pose(-1500, 900, 250, 90, 35) + "hold UP\n" + HIT + WRECK % 2 + "wait 12\nshot dust\nuntil g_state 4 == 4 200\n"
SCEN["crash_bump"] = start(0, 1, 0, 1) + pose(230, -215, 95.3, 0, 6.5) + "poke ct+12 f 0.5\nhold A\n" + HIT + WRECK % 2 + "wait 12\nshot bump\nuntil g_state 4 == 4 200\n"
SCEN["crash_hangar"] = start(0, 1, 0, 1) + pose(230, -185, 101, 0, 45) + HIT + WRECK % 1 + "until fl+168 f > 3 1\n" + FALLEN + "wait 20\nshot below\n"
SCEN["crash_tower"] = start(0, 11, 0, 1) + pose(11254, 21400, 100, 0, 120) + HIT + WRECK % 1 + "until fl+168 f > 20 1\nwait 20\nshot tower\n" + FALLEN + "wait 20\nshot below\n"
SCEN["crash_jumbo"] = start(0, 10, 0, 1) + pose(-3000, 1500, 400, 90, 120) + "hold UP\n" + HIT + WRECK % 1 + "wait 20\nshot fireball\npeek dbgFps 4 fps\nuntil g_state 4 == 4 400\n"
SCEN["crash_fight"] = start(5, 6, 0, 1) + "wait 60\n" + pose(-1500, 900, 250, 90, 90) + "hold UP\n" + HIT + WRECK % 1 + "wait 20\nshot fireball\nuntil g_state 4 == 4 400\n"
SCEN["crash_shot"] = start(5, 6, 0, 1) + "wait 60\npoke fight+24 f 99\npoke fl+16 d 420\npoke fight+36 f 0.01\nuntil fight+40 1 == 1 1800\nuntil npuff 4 > 12 5\nwait 20\nshot parachute\n"
SCEN["crash_aloft"] = start(0, 1, 0, 1) + pose(-1500, 900, 900, 90, 60) + "poke fl+72 f 200\nwait 5\n" + HIT + WRECK % 0 + "until g_state 4 == 4 200\n"      # overstressed up there: no ground, no fire
# street lamps: plenty over Birmingham, few in the hills, all there soon after a jump and none by day
SCEN["lamps_city"] = start(0, 1, 0, 1, sky=3) + pose(60000, -23720, 700, 90, 50) + "wait 120\nuntil statLamps 4 > 500 1\nwait 300\nuntil statLamps 4 < 1000 1\nuntil dbgFps 4 > 55 60\nshot city\n"
SCEN["lamps_hills"] = start(0, 1, 0, 1, sky=3) + pose(-40000, -10000, 900, 270, 50) + "wait 300\nuntil statLamps 4 < 200 1\nshot hills\n"
SCEN["lamps_day"] = start(0, 1, 0, 1, sky=1) + pose(60000, -23720, 700, 90, 50) + "wait 120\nuntil statLamps 4 == 0 1\nshot day\n"


def hud_boxes():
    """Text boxes that are on screen together must not share a character cell, or one hides part of the other."""
    import re
    src = open(ROOT + "/source/ui.c").read()
    room = int(re.search(r"#define HTILES (\d+)", src)[1])
    names = re.search(r"HB_SPEED.*?HB_NAME", open(ROOT + "/source/ui.h").read(), re.S)[0].replace("\n", " ").split(",")
    names = [n.strip() for n in names][:-1]
    rows = [tuple(map(int, r)) for r in re.findall(r"\{(\d+), (\d+), (\d+), (\d+), (\d+)\}", src)]
    (_, _, mw, mh, mark), rows, bad = rows[-1], rows[:len(names)], []       # the marker moves about, and gives way to the others
    apart = ("HB_KEYS", "HB_MSG", "HB_RADIO")               # what Y does stands in for the other two, which keysBox() hides
    for i, (x, y, w, h, t) in enumerate(rows):
        for j in range(i):
            X, Y, W, H, T = rows[j]
            if names[i] == "HB_KEYS" and names[j] in apart:
                continue
            if x < X + W and X < x + w and y < Y + H and Y < y + h:
                bad.append(f"{names[i]} covers {names[j]}")
            if t < T + W * H and T < t + w * h:
                bad.append(f"{names[i]} and {names[j]} share tiles")
        if t < mark + mw * mh and mark < t + w * h or t + w * h > room:
            bad.append(f"{names[i]}: tiles")
    return len(rows), bad


def run(name):
    d = f"{OUT}/{name}"
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        os.remove(f"{d}/{f}")
    steps, card, bad, vals = SCEN[name], [], [], {}
    if isinstance(steps, list):
        card = ["--sd", d + "/card.img"]
    else:
        steps = [steps]
    for i, script in enumerate(steps):
        if callable(script):
            bad += [x for x in [script(card[1])] if x]
            continue
        n = i or ""
        open(f"{d}/script{n}.txt", "w").write(emulator.summer(script))
        p = emulator.run([ROOT + "/build/dsrun", ROOT + "/ShobdonAirfieldDS.nds", f"{d}/script{n}.txt", d, "--elf", ROOT + "/build/ShobdonAirfieldDS.elf", "--jit", "--fast", *card], 400)
        log = [x for x in p.stdout.splitlines() if x.startswith("[")]
        open(f"{d}/log{n}.txt", "w").write(p.stdout + p.stderr)
        bad += [f"{n} {x}".strip() for x in log if "FAILED" in x or "TIMEOUT" in x] + [x for x in (p.stdout + p.stderr).splitlines() if "undefined" in x]
        vals |= {x.split()[1]: x.split("= ")[1] for x in log if " = " in x}
        if p.returncode:
            bad.append(f"exit {p.returncode}")
    if "landed" in vals and vals["landed"] != "1":
        bad.append("not landed")
    if card and not bad:
        os.remove(card[1])                                  # (it has the whole game on it)
    return name, bad, vals


if __name__ == "__main__":
    want = [n for n in SCEN if len(sys.argv) < 2 or any(a in n for a in sys.argv[1:])]
    want.sort(key=lambda n: -len(str(SCEN[n])))
    fails = 0
    n, bad = hud_boxes()
    fails += bool(bad)
    print("FAIL " if bad else "ok   ", f"{n} text boxes", *bad, flush=True)
    with cf.ThreadPoolExecutor(4) as ex:
        for name, bad, vals in ex.map(run, want):
            fails += bool(bad)
            print(("FAIL " if bad else "ok   ") + f"{name:18}", " ".join(f"{k}={v}" for k, v in vals.items()), *bad, sep="  ", flush=True)
    print(f"{len(want) + 1 - fails}/{len(want) + 1} passed")
    sys.exit(fails > 0)
