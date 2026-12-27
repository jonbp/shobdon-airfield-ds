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
touch 200 40
until optMusic 1 == 1 5
touch 200 65
until optTips 1 == 1 5
touch 200 95
until optRadio 1 == 1 5
touch 200 123
until setup+28 4 == 0 5
touch 200 152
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
until setup+4 4 == 6 1
shot dogfight
touch 70 30
until setup 4 == 4 5
until setup+4 4 == 3 1
touch 245 30
until setup 4 == 5 5
until setup+4 4 == 6 1
until setup+20 4 == 1 1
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
until setup+4 4 == 11 5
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
# The program must leave room for 2 MB of scenery (worldStart in source/world.c); with less, loading falls behind on a DS
SCEN["memory"] = "wait 60\nuntil g_state 4 == 0 900\nuntil ringSize 4 == 2097152 1\n"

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
SCEN["defend"] = fight(6) + "fight 9000\nuntil fight 4 > 0 1\nuntil fight+52 4 > 1 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+52 4 hangars\n"
SCEN["defend_lost"] = fight(6) + "poke fight+52 4 1\nuntil fight+48 1 == 1 12000\nwait 60\nshot bombed\n" + OVER + "until result+4 4 == 0 1\n"
SCEN["defend_won"] = fight(6) + "poke fight+8 4 4\npoke fight 4 10\nuntil fight+33 1 == 1 60\nuntil fight+48 1 == 0 1\n" + OVER + "until result+4 4 == 3 1\n"
SCEN["escort"] = fight(7) + "fight 5000\nuntil fight 4 > 0 1\nuntil fight+56 f < 60 1\nuntil fl+200 4 == 0 1\npeek fight 4 down\npeek fight+56 f dakota\n"
SCEN["escort_home"] = fight(7) + "poke pal+4 f 2600\npoke pal+12 f 0\nuntil fight+33 1 == 1 600\nuntil fight+48 1 == 0 1\n" + OVER + "until result+4 4 > 0 1\n"
SCEN["escort_lost"] = fight(7) + "poke fight+56 f 98\nuntil foe 1 == 1 1200\n" + "poke foe+121 1 1\nwait 150\n" * 8 + "until fight+48 1 == 1 9000\nwait 200\nshot falling\n" + OVER + "until result+4 4 == 0 1\n"       # (+121: it is after the Dakota; left to itself it may choose us)
# (put back at a height where the raiders can follow: left in a shallow dive it skims the ground, out of their reach, for ever.
# And whoever is left goes home: a lone bomber would just fly on, and no more fighters would come)
SCEN["raids"] = fight(8) + "fight 5000\nuntil fight+60 4 > 0 1\npoke fl+16 d 900\npoke fl+224 f 0\npoke fight+24 f 97\npoke fight+8 4 8\n" + "".join(f"poke foe+{i * 128} 1 0\n" for i in range(4)) + "until fight+36 f > 0 9000\nuntil fl+200 4 == 8 1500\n" + OVER + "peek fight+60 4 score\npeek fight+64 4 best\n"
# The crew of a bomber that is shot down jump; B follows them
SCEN["parachutes"] = FIGHT + "until foe 1 == 1 600\npoke foe+80 f 1\nfight 3000\nuntil fight 4 > 0 1\nhold B\nwait 120\nshot down\nrel\nwait 30\nuntil g_state 4 == 2 1\n"

# Other traffic: calls on the radio, goes round again for somebody on the runway, does not hit an aircraft that waits; flying into one ends the flight
SCEN["traffic_go_around"] = start(0, 1, 0, 1, wx=1) + "until nq 4 > 0 600\nuntil nrec 4 > 250 1\npoke plane+20 f 303\nuntil plane+28 f > 0 2400\nwait 500\nshot over\nuntil plane+28 f == 0 9000\nuntil fl+200 4 == 0 1\nuntil g_started 1 == 0 1\n"
SCEN["traffic_collision"] = start(0, 1, 0, 1, wx=1) + pose(-596, 3061, 401, 95, 41).replace("poke dbgHold 4 0\n", "poke plane+20 f 142\npoke dbgHold 4 0\n") + "until fl+200 4 == 9 60\nwait 30\nshot bang\nuntil g_state 4 == 4 600\nwait 40\nshot result\n"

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
SCEN["no_card"] = "wait 60\nuntil saveFile 4 == 0 1\n" + MENU_ + "press X\nuntil page 4 == 7 5\nshot logbook\npress B\npress RIGHT\npress RIGHT\npress A\nuntil page 4 == 2 5\nshot options\npress B\npress B\nuntil g_state 4 == 0 200\nwait 60\n" + MENU_
# how light it is, by the sun over Shobdon and the clocks in Britain: 0 dawn, 1 day, 2 dusk, 3 night
for i, (when, light) in enumerate({"2026 12 27 6 0": 3, "2026 12 27 8 20": 0, "2026 12 27 12 0": 1, "2026 12 27 16 10": 2, "2026 12 27 17 30": 3, "2026 6 21 4 55": 0, "2026 6 21 20 30": 1, "2026 6 21 21 30": 2,
                                   "2026 6 21 0 30": 3, "2026 3 28 18 30": 2, "2026 3 29 18 30": 1, "2026 10 24 16 30": 1, "2026 10 25 16 30": 2, "2028 2 29 12 0": 1}.items()):
    SCEN[f"clock_{i}"] = f"clock {when}\nwait 60\npoke setup+32 4 1\n{MENU_}wait 70\nuntil setup+16 4 == {light} 1\n"


def hud_boxes():
    """Text boxes that are on screen together must not share a character cell, or one hides part of the other."""
    import re
    src = open(ROOT + "/source/ui.c").read()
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
        if t < mark + mw * mh and mark < t + w * h or t + w * h > 448:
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
        open(f"{d}/script{n}.txt", "w").write(script)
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
