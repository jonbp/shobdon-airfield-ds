#!/usr/bin/env python3
"""The game's music: scores, the compiler that turns them into nitrofs/music.bin, and an offline renderer.

    tools/.venv/bin/python tools/assets/music.py            report on the scores (length, voices, clashes)
    tools/.venv/bin/python tools/assets/music.py DIR        also render reference mixes to DIR/ref_NAME.wav

All of it is original and written for this game.  It is in D, in a slow three, so that the menu's A-E chime (fifth and ninth of
D) always fits, and every piece shares one tempo so that they can follow each other.
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import instruments as I  # noqa: E402
from instruments import midi  # noqa: E402

EIGHTH = 22                                     # ticks (video frames at 59.83 Hz): 81.6 crotchets a minute
BAR = 6 * EIGHTH
FADE = 110                                      # ticks over which a cue dies away at its end, as in source/audio.c
PHRASE = 4 * BAR                                # pads are bowed afresh, and switched-off music resumes, at multiples of this

# ---------------------------------------------------------------- harmony
# chord: the notes it is made of; what the keys pick from, low to high (0-4); what the pad holds
CHORDS = {                                      # whole tones around middle C beat harshly, so the voicings are open there
    "D":     ("D F# A E",    "D3 A3 D4 F#4 A4",    "A3 D4 F#4"),
    "D~":    ("D F# A C#",   "D3 A3 F#4 A4 F#4",   "A3 F#4"),         # leaves room for the tune's C#
    "D/F#":  ("D F# A E",    "F#3 A3 D4 F#4 A4",   "A3 D4 F#4"),
    "D/A":   ("D F# A",      "A3 D4 F#4 A4 D4",    "A3 D4 F#4"),
    "Bm7":   ("B D F# A",    "F#3 B3 D4 F#4 A4",   "B3 D4 F#4"),
    "Gmaj7": ("G B D F# A",  "G3 B3 D4 F#4 A4",    "B3 D4 F#4"),
    "G/D":   ("G B D F# A",  "D3 B3 D4 F#4 G3",    "B3 D4 F#4"),
    "Gm6":   ("G Bb D E",    "G3 Bb3 D4 G4 Bb4",   "Bb3 D4 G4"),
    "Gm6/D": ("G Bb D E",    "D3 Bb3 D4 G4 Bb4",   "Bb3 D4 G4"),
    "Em7":   ("E G B D",     "E3 G3 B3 D4 G4",     "B3 D4 G4"),
    "F#m7":  ("F# A C# E",   "F#3 A3 C#4 E4 A4",   "A3 C#4 E4"),
    "A7sus": ("A D E G",     "E3 A3 D4 G4 A4",     "A3 D4 G4"),
    "A7":    ("A C# E G",    "E3 A3 C#4 G4 A4",    "A3 C#4 G4"),
    "A/C#":  ("A C# E",      "E3 A3 C#4 E4 A4",    "A3 C#4 E4"),
    "A/G":   ("A C# E G",    "E3 A3 C#4 E4 A4",    "A3 C#4 E4"),
}

# ---------------------------------------------------------------- scores
# One bar to a line, six quavers to a bar.  Columns:
#   chords    NAME, or NAME:n NAME:n when the bar is split
#   bass, flute, second flute, tune on the keys     NOTE:length ...   "-" is a rest
#   keys      one figure per quaver: which note of the chord to pick, "." to let it ring
# "[name level]" starts a section and sets how loud it is played.
TITLE = """
[intro 0.80]
D               | D3:6          | 0 1 2 3 4 3 | -:6                  |                |
G/D             | D3:6          | 0 1 2 3 2 1 | -:6                  |                |
D               | D3:6          | 0 1 2 3 4 3 | -:6                  |                |
A7sus:4 A7:2    | A2:4 A2:2     | 0 1 2 3 2 1 | -:4 B4:1 C#5:1       |                |
[A 0.92]
D~              | D3:6          | 0 1 2 3 2 1 | D5:2 C#5:3 A4:1      |                |
Bm7             | B2:6          | 0 1 2 3 2 1 | B4:4 F#4:2           |                |
Gmaj7           | G2:6          | 0 1 2 3 2 1 | A4:2 B4:3 D5:1       |                |
A7sus:4 A7:2    | A2:4 A2:2     | 0 1 2 3 2 1 | E5:6                 |                |
D/F#            | F#2:6         | 0 1 2 4 3 1 | F#5:2 E5:3 D5:1      |                |
Gmaj7           | G2:4 B2:2     | 0 1 2 3 2 1 | B4:4 D5:2            |                |
Em7             | E2:6          | 0 1 2 3 2 1 | B4:2 A4:3 G4:1       |                |
A7sus:4 A7:2    | A2:4 C#3:2    | 0 1 2 3 2 1 | A4:4 B4:1 C#5:1      |                |
[A' 1.00]
D~              | D3:6          | 0 1 2 3 2 1 | D5:2 C#5:3 A4:1      |                |
Bm7             | B2:6          | 0 1 2 3 2 1 | B4:4 F#4:2           |                |
Gmaj7           | G2:6          | 0 1 2 3 2 1 | D4:2 A4:3 B4:1       |                |
A/C#            | C#3:6         | 0 1 2 3 2 1 | C#5:4 E5:2           |                |
Bm7             | B2:6          | 0 1 2 3 2 1 | D5:3 C#5:1 B4:2      |                |
Em7             | E2:4 G2:2     | 0 1 2 3 2 1 | G4:4 B4:2            |                |
A7sus:4 A7:2    | A2:6          | 0 1 2 3 2 1 | A4:3 G4:1 E4:2       |                |
D               | D3:4 A2:2     | 0 1 2 4 3 1 | F#4:6                |                |
[B 1.04]
Gmaj7           | G2:6          | 0 . 2 . 3 . | B4:2 D5:2 F#5:2      |                |
A/G             | G2:6          | 0 . 2 . 3 1 | E5:5 -:1             |                |
F#m7            | F#2:6         | 0 . 2 . 3 . | C#5:2 E5:3 F#5:1     |                |
Bm7             | B2:6          | 0 . 3 . 4 1 | D5:4 A4:2            |                |
Em7             | E2:6          | 0 . 2 . 3 . | B4:2 D5:2 G5:2       |                |
Gm6             | G2:6          | 0 . 2 . 3 1 | E5:4 D5:2            |                |
D/A             | A2:6          | 0 . 1 . 2 1 | F#5:3 E5:1 D5:2      |                |
A7sus:4 A7:2    | A2:4 A2:2     | 0 1 2 3 2 1 | E5:4 C#5:2           |                |
[A" 1.04]
D~              | D3:6          | 0 1 2 3 2 1 | D5:2 C#5:3 A4:1      | F#4:2 E4:4     |
Bm7             | B2:6          | 0 1 2 3 2 1 | B4:4 A4:1 F#4:1      | D4:6           |
Gmaj7           | G2:6          | 0 1 2 3 2 1 | A4:2 B4:3 D5:1       | D4:6           |
A7sus:4 A7:2    | A2:4 C#3:2    | 0 1 2 3 2 1 | E5:4 F#5:1 G5:1      | G4:4 -:2       |
D/F#            | F#2:6         | 0 1 2 4 3 1 | F#5:2 E5:3 D5:1      | A4:6           |
Gmaj7           | G2:4 B2:2     | 0 1 2 3 2 1 | B4:3 A4:1 F#4:2      | D4:6           |
Em7:4 A7:2      | E2:4 A2:2     | 0 1 2 3 2 1 | B4:1 A4:1 G4:2 E4:2  |                |
D               | D3:6          | 0 1 2 4 3 1 | D4:6                 |                |
[outro 0.80]
G/D             | D3:6          | 0 . 1 . 2 . | -:6                  |                | B4:2 A4:3 F#4:1
D               | D3:6          | 0 . 1 . 2 . | -:6                  |                | A4:6
Gm6/D           | D3:6          | 0 . 1 . 2 . | -:6                  |                | Bb4:3 A4:1 G4:2
D               | D3:6          | 0 . 1 . 2 . | -:6                  |                | F#4:6
"""

MENU = """
[one 0.85]
D               | D3:6          | 0 . 1 . 2 . | -:6                  |                |
D               | -:6           | . . 1 . 4 . | -:6                  |                |
Gmaj7           | G2:6          | 0 . 1 . 2 . | -:6                  |                |
Gmaj7           | -:6           | . . 1 . 3 . | -:6                  |                |
Bm7             | B2:6          | 0 . 2 . 3 . | F#4:4 A4:2           |                |
Bm7             | -:6           | . . 1 . 3 . | B4:6                 |                |
Em7             | E2:6          | 0 . 2 . 3 . | G4:3 A4:1 B4:2       |                |
A7sus:4 A7:2    | A2:6          | 0 . 1 . 2 . | A4:6                 |                |
[two 0.92]
D~              | D3:6          | 0 . 1 . 2 . | D5:2 C#5:4           |                |
D               | -:6           | . . 1 . 4 . | A4:6                 |                |
Gmaj7           | G2:6          | 0 . 1 . 2 . | B4:4 F#4:2           |                |
Gmaj7           | -:6           | . . 1 . 3 . | -:6                  |                |
D/F#            | F#2:6         | 0 . 1 . 2 . | A4:2 B4:2 D5:2       |                |
Em7             | E2:6          | 0 . 2 . 3 . | B4:6                 |                |
A7sus:4 A7:2    | A2:6          | 0 . 1 . 2 . | A4:4 E4:2            |                |
D               | D3:6          | 0 . 1 . 2 . | F#4:6                |                |
[three 0.88]
Gmaj7           | G2:6          | 0 . . . . . | -:6                  |                | B4:2 F#4:2 D4:2
F#m7            | F#2:6         | 0 . . . . . | -:6                  |                | A4:2 E4:2 C#4:2
Em7             | E2:6          | 0 . . . . . | -:6                  |                | G4:2 D4:2 B3:2
D               | D3:6          | 0 . . . . . | -:6                  |                | F#4:4 A4:2
Gmaj7           | G2:6          | 0 . . . . . | -:6                  |                | B4:2 F#4:2 D4:2
F#m7            | F#2:6         | 0 . . . . . | -:6                  |                | A4:2 E4:2 C#4:2
Gm6             | G2:6          | 0 . . . . . | -:6                  |                | Bb4:2 G4:2 D4:2
A7sus:4 A7:2    | A2:6          | 0 . . . 2 . | -:6                  |                | A4:4 -:2
[four 0.90]
D               | D3:6          | 0 . 1 . 2 . | -:6                  |                |
D               | -:6           | . . 1 . 4 . | -:6                  |                |
Gmaj7           | G2:6          | 0 . 1 . 2 . | D5:4 B4:2            |                |
Gmaj7           | -:6           | . . 1 . 3 . | A4:6                 |                |
Bm7             | B2:6          | 0 . 2 . 3 . | F#4:4 A4:2           |                |
Gm6             | G2:6          | 0 . 2 . 3 . | G4:4 E4:2            |                |
D/A             | A2:6          | 0 . 1 . 2 . | F#4:6                |                |
A7sus:4 A7:2    | A2:6          | 0 . 1 . 2 . | E4:4 -:2             |                |
"""

# The result page's chime (A then E) sounds just before these.
GOOD = """
[lift 1.00]
Gmaj7:2 A7sus:4 | G2:2 A2:4     | 0 2 0 2 4 2 | B4:1 D5:1 E5:3 D5:1  | -:2 G4:4       |
D               | D3:6          | 0 1 2 3 4 . | F#5:6                | A4:6           |
"""
POOR = """
[oh well 0.90]
Bm7             | B2:6          | 0 . 2 . 3 . | A4:2 F#4:3 E4:1      |                |
Gm6             | G2:6          | 0 . 1 . 2 . | D4:4 E4:2            |                |
D               | D3:6          | 0 . 1 . 3 . | F#4:6                |                |
"""

#         score, loops, silent quavers before it starts
PIECES = {"title": (TITLE, True, 0), "menu": (MENU, True, 0), "good": (GOOD, False, 1), "poor": (POOR, False, 0)}

# part: instrument, volume (0-127), pan (0 left, 64 centre, 127 right)
MIX = {"flute": ("flute", 44, 70), "echo": ("flute", 14, 30), "second": ("flute", 26, 42), "keys": ("keys", 54, 58),
       "tune": ("keys", 66, 74), "bass": ("bass", 60, 64), "pad": ("pad", 22, 64)}
ECHO = 2 * EIGHTH                               # delay of the flute's echo


# ---------------------------------------------------------------- score -> notes
class Note:
    def __init__(self, t, dur, part, pitch, vol, pan, chord):
        self.t, self.dur, self.part, self.pitch, self.vol, self.pan, self.chord = t, dur, part, pitch, vol, pan, chord
        self.inst = MIX[part][0]


def cells(text):
    """'D5:2 C#5:4' -> [(0, 2, 'D5'), (2, 4, 'C#5')]"""
    out, at = [], 0
    for w in text.split():
        name, n = w.split(":") if ":" in w else (w, 6)
        out.append((at, int(n), name))
        at += int(n)
    assert at in (0, 6), text
    return out


def read(name):
    """Expand a score into notes.  Returns (notes, length in ticks)."""
    text, loops, lead = PIECES[name]
    r = np.random.default_rng(1)
    level, bar, notes, chords = 1.0, 0, [], []
    for row in filter(None, map(str.strip, text.splitlines())):
        if row[0] == "[":
            level = float(row.strip("[]").split()[-1])
            continue
        col = [c.strip() for c in row.split("|")] + [""] * 6
        t0 = lead * EIGHTH + bar * BAR
        split = cells(col[0])
        chords += [(t0 + at * EIGHTH, n * EIGHTH, c, level) for at, n, c in split]
        for part, c in (("bass", col[1]), ("flute", col[3]), ("second", col[4]), ("tune", col[5])):
            _, vol, pan = MIX[part]
            for at, n, p in cells(c):
                if p != "-":
                    ch = [c for a, k, c in split if a <= at][-1]
                    touch = 1.0
                    if MIX[part][0] == "flute":             # high notes a little softer, low ones a little fuller, passing notes light
                        touch = 2 ** ((midi("A4") - midi(p)) / 36) * (0.88 if n == 1 else 1)
                    notes.append(Note(t0 + at * EIGHTH, n * EIGHTH, part, midi(p), vol * level * touch, pan, ch))
        fig = col[2].split()
        assert len(fig) == 6, row
        for i, g in enumerate(fig):
            if g != ".":
                ch = [c for a, k, c in split if a <= i][-1]
                p = midi(CHORDS[ch][1].split()[int(g)])
                touch = (1.0, 0.72, 0.84, 0.74, 0.86, 0.70)[i] * r.uniform(0.94, 1.06)          # first beat leaned on, off-beats light
                notes.append(Note(t0 + i * EIGHTH + int(r.integers(0, 2)), 0, "keys", p, MIX["keys"][1] * level * touch,
                                  int(np.clip(MIX["keys"][2] + (p - 60) * 2.2, 24, 104)), ch))
        bar += 1
    end = lead * EIGHTH + bar * BAR

    # keys ring on until the harmony moves to a chord without them, or the tune steps to the next note
    struck = [n for n in notes if n.inst == "keys"]
    for i, n in enumerate(struck):
        stop = [m.t for m in struck[i + 4:i + 5]]                                                   # four fingers
        stop += [t for t, _, c, _ in chords if t > n.t and n.pitch % 12 not in tones(c)]
        stop += [m.t for m in struck if m.t > n.t and m.part == n.part and abs(m.pitch - n.pitch) <= (2 if n.part == "tune" else 1)]
        n.dur = min(stop + [end + BAR]) - n.t
    # pads: hold common tones through chord changes; at each new phrase the held ones are bowed afresh, one after another
    held = {}
    for i, (t, d, c, level) in enumerate(chords):
        want = [midi(p) for p in CHORDS[c][2].split()]
        for p in [p for p in held if p not in want]:
            del held[p]
        for k, p in enumerate(want):
            if p in held and (t - lead * EIGHTH) % PHRASE:
                held[p].dur = t + d - held[p].t
                continue
            late = 0
            if p in held:
                late = (2 * k + 1) * EIGHTH
                held[p].dur = t + late - held[p].t
            held[p] = Note(t + late, d - late, "pad", p, MIX["pad"][1] * level, (30, 64, 98)[k], c)
            notes.append(held[p])
    # the flute's echo: a quiet copy a crotchet later on the other side, cut short where it would rub against the tune or the harmony
    lead_line = [n for n in notes if n.part == "flute"]
    for n in lead_line:
        if n.dur <= EIGHTH:                     # passing notes would only blur
            continue
        at = [c for t, _, c, _ in chords if t <= n.t + ECHO][-1]
        e = Note(n.t + ECHO, n.dur, "echo", n.pitch, n.vol * MIX["echo"][1] / MIX["flute"][1], MIX["echo"][2], at)
        for m in lead_line:
            if m.t < e.t + e.dur and m.t + m.dur > e.t and abs(m.pitch - e.pitch) in (1, 13):
                e.dur = max(0, m.t - e.t)
        for t, d, c, _ in chords:
            if t < e.t + e.dur and t + d > e.t and e.pitch % 12 not in tones(c) and tones(c) & {(e.pitch + 1) % 12, (e.pitch - 1) % 12}:
                e.dur = max(0, t - e.t)
        if e.dur > EIGHTH // 2 and e.t < end:
            notes.append(e)
    # starting a sample costs the DS a round trip to its other processor, so no two start in the same tick (1/60 s):
    # the tune goes first, the soft-edged parts wait
    taken = set()
    for n in sorted(notes, key=lambda n: (n.t // 4, ("flute", "bass", "tune", "keys", "second", "pad", "echo").index(n.part))):
        t = n.t
        while t in taken:
            t += 1
        taken.add(t)
        n.t, n.dur = t, n.dur - (t - n.t)
    notes.sort(key=lambda n: n.t)
    if not loops:                               # a cue's last chord is let go by the player, slowly (release() at the end of step())
        for n in notes:
            if n.t + n.dur >= end:
                n.dur += FADE
    return notes, end


def tones(chord):
    return {midi(x + "4") % 12 for x in CHORDS[chord][0].split()}


# ---------------------------------------------------------------- notes -> samples and events
def compile_all():
    """Returns (samples, tracks, stats): samples are dicts ready to pack or render, tracks are (name, events, ticks, loops)."""
    scores = {k: read(k) for k in PIECES}
    use = sorted({(n.inst, n.pitch) for notes, _ in scores.values() for n in notes})
    roots = sorted({(i, *I.source(i, p)[:2]) for i, p in use})
    raw, loops = [], []
    for inst, root, made in roots:
        x, loop = I.KIT[inst][0](root, I.CLOCK / made)
        raw.append(x)
        loops.append(loop)
    for inst in I.KIT:                          # one gain per instrument, so its notes stay even
        mine = [k for k, r in enumerate(roots) if r[0] == inst]
        g = I.PEAK * 32767 / max(np.abs(raw[k]).max() for k in mine)
        for k in mine:
            raw[k] = raw[k] * g
    coded = dict(zip(roots, zip(I.encode(raw, loops), loops)))
    samples, index = [], {}
    for inst, pitch in use:
        root, made, timer = I.source(inst, pitch)
        (data, pcm), loop = coded[inst, root, made]
        index[inst, pitch] = len(samples)
        samples.append(dict(inst=inst, pitch=pitch, root=root, timer=timer, data=data, pcm=pcm, loop=loop, attack=I.KIT[inst][1], release=I.KIT[inst][2], breath=I.KIT[inst][3],
                            ring=0 if loop is not None else int(np.ceil(len(pcm) * timer / 512 / I.TICK)) + 1))
    tracks = []
    for name, (notes, ticks) in scores.items():
        ev = [(n.t, max(1, n.dur), index[n.inst, n.pitch], max(1, round(n.vol)), n.pan) for n in notes]
        tracks.append((name, sorted(ev), ticks, PIECES[name][1]))
    return samples, tracks, scores


def build(write):
    """nitrofs/music.bin, read by source/audio.c"""
    samples, tracks, _ = compile_all()
    body, where = b"", {}
    for s in samples:
        k = (s["inst"], s["root"])
        if k not in where:
            where[k] = len(body)
            body += s["data"]
    head = 12 + 16 * len(samples) + 12 * len(tracks)
    nev = sum(len(t[1]) for t in tracks)
    pcm = head + 8 * nev
    out = struct.pack("<4sHHI", b"MUS1", len(samples), len(tracks), pcm + len(body))
    for s in samples:
        words = len(s["data"]) // 4
        point = 0 if s["loop"] is None else 1 + s["loop"] // 8
        out += struct.pack("<IHHHHBBH", pcm + where[s["inst"], s["root"]], words - point, point, I.rate_arg(s["timer"]), s["ring"], s["attack"], s["release"], s["breath"])
    at = 0
    for name, ev, ticks, loops in tracks:
        out += struct.pack("<IHHHH", head + 8 * at, len(ev), ticks, int(loops), BAR)
        at += len(ev)
    for _, ev, _, _ in tracks:
        for t, dur, smp, vol, pan in ev:
            out += struct.pack("<HHBBBx", t, dur, smp, vol, pan)
    write("music.bin", out + body)


# ---------------------------------------------------------------- the player, in Python: the same steps as musicTick()
FIRST = 2                                       # libnds hands out channels from 0 up: leave the first two to sound effects


def play(samples, plan, ticks):
    """Run the sequencer.  plan: [(track, tick to start it at)].  Returns (voices, messages per tick, sounding per tick)."""
    ch = [None] * 16
    voices, msgs, busy = [], np.zeros(ticks, int), np.zeros(ticks, int)
    plan = list(plan)
    cur, pos, k = None, 0, 0
    for now in range(ticks):
        for c in range(FIRST, 16):
            v = ch[c]
            if not v:
                continue
            v["gain"].append(v["lev"] >> 7)
            if v["ring"]:
                v["ring"] -= 1
                if not v["ring"]:
                    ch[c] = None
                    continue
            if v["left"]:
                v["left"] -= 1
                if not v["left"]:
                    v["step"] = -(v["lev"] // v["rel"]) - 1
            if v["step"]:
                was = v["lev"] >> 7
                v["lev"] += v["step"]
                if v["lev"] <= 0:
                    v["end"] = now
                    ch[c] = None
                    msgs[now] += 1
                    continue
                if v["step"] > 0 and v["lev"] >= v["top"]:
                    v["lev"], v["step"] = v["top"], v["fall"]
                if v["lev"] >> 7 != was:
                    msgs[now] += 1
                v["gain"][-1] = v["lev"] >> 7
        if plan and now >= plan[0][1] and (cur is None or not cur[3] or pos % BAR == 0):
            cur, pos, k = plan.pop(0)[0], 0, 0
            for v in filter(None, ch):
                v["left"], v["step"] = 0, -(v["lev"] // 24) - 1
        if cur:
            while k < len(cur[1]) and cur[1][k][0] <= pos:
                _, dur, smp, vol, pan = cur[1][k]
                k += 1
                free = [c for c in range(15, FIRST - 1, -1) if not ch[c]]
                c = free[0] if free else min(range(15, FIRST - 1, -1), key=lambda c: (ch[c]["step"] > 0, ch[c]["lev"]))
                if ch[c]:
                    ch[c]["end"] = now
                s = samples[smp]
                top = vol << 7
                a, fall = s["attack"], -(top // s["breath"]) if s["breath"] else 0
                v = dict(smp=smp, start=now, pan=pan, top=top, lev=0 if a else top, step=top // a if a else fall, fall=fall, left=dur, rel=s["release"],
                         ring=s["ring"], gain=[], end=None, stolen=bool(ch[c]))
                ch[c] = v
                voices.append(v)
                msgs[now] += 2
            pos += 1
            if pos >= cur[2]:
                pos, k = 0, 0
                if not cur[3]:
                    cur = None
                    for v in filter(None, ch):
                        v["left"], v["step"] = 0, -(v["lev"] // FADE) - 1
        busy[now] = sum(v is not None for v in ch)
    return voices, msgs, busy


def render(samples, voices, ticks):
    """Mix voices the way the DS does: nearest sample, 7-bit volumes, no interpolation.  Returns float stereo at the mixer rate."""
    N = int(ticks * I.TICK)
    out = np.zeros((N + 1, 2))
    for v in voices:
        s = samples[v["smp"]]
        g = np.array(v["gain"][1:] + [v["gain"][-1]] if v["gain"] else [v["lev"] >> 7], float)
        a, b = int(v["start"] * I.TICK), min(N, int((v["start"] + len(g)) * I.TICK))
        if v["end"]:
            b = min(b, int(v["end"] * I.TICK))
        i = (np.arange(b - a) * 512 / s["timer"]).astype(int)
        x, L = s["pcm"], s["loop"]
        if L is None:
            y = np.where(i < len(x), x[np.minimum(i, len(x) - 1)], 0)
        else:
            y = x[np.where(i < len(x), i, L + (i - L) % (len(x) - L))]
        k = np.minimum((np.arange(b - a) / I.TICK).astype(int), len(g) - 1)
        y = y / 32768 * np.where(g[k] == 127, 128, g[k]) / 128
        out[a:b, 0] += y * (128 - v["pan"]) / 128
        out[a:b, 1] += y * v["pan"] / 128
    return out


def save(path, x, rate=round(I.MIX)):
    import wave
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes((np.clip(x, -1, 0.99997) * 32768).astype("<i2").tobytes())


# ---------------------------------------------------------------- checks on the score itself
def name(p):
    return ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "Bb", "B"][p % 12] + str(p // 12 - 1)


def clashes(notes, shortest=EIGHTH // 2):
    """Every semitone-type overlap (minor 2nd, major 7th, minor 9th) and every note foreign to its chord, with how long it lasts."""
    rub, foreign = {}, {}
    ring = {"keys": 90, "bass": 80}             # ticks after which a struck note has died away too far to clash
    ends = [n.t + min(n.dur, ring.get(n.inst, 1 << 30)) for n in notes]
    for i, a in enumerate(notes):
        if a.pitch % 12 not in tones(a.chord) and a.part != "echo":
            foreign.setdefault((a.part, name(a.pitch), a.chord), []).append(a.dur)
        for j in range(i + 1, len(notes)):
            b = notes[j]
            if b.t >= ends[i]:
                break
            over = min(ends[i], ends[j]) - b.t
            lo, hi = sorted((a, b), key=lambda n: n.pitch)
            gap = hi.pitch - lo.pitch
            if gap % 12 in (1, 11) and over >= shortest:
                key = (gap, lo.part, name(lo.pitch), hi.part, name(hi.pitch), b.chord)
                rub.setdefault(key, []).append(over)
    return rub, foreign


def report(samples, tracks, scores):
    data = {}
    for s in samples:
        data[s["inst"], s["root"]] = len(s["data"])
    for inst in I.KIT:
        print(f"  {inst:6}{sum(k[0] == inst for k in data):3} samples {sum(v for k, v in data.items() if k[0] == inst):7} bytes")
    print(f"  total {sum(data.values())} bytes of samples, {sum(len(t[1]) for t in tracks)} events x 8 bytes")
    for trk in tracks:
        nm, ev, ticks, loops = trk
        voices, msgs, busy = play(samples, [(trk, 0)], ticks * (2 if loops else 1) + FADE)
        starts = np.bincount([e[0] for e in ev])
        print(f"{nm}: {ticks / 59.8261:.1f} s, {ticks // BAR} bars, {len(ev)} notes, channels peak {busy.max()} mean {busy.mean():.1f}, "
              f"messages per tick peak {msgs.max()} mean {msgs.mean():.2f}, starts per tick peak {starts.max()}, stolen {sum(v['stolen'] for v in voices)}")
        rub, foreign = clashes(scores[nm][0])
        for (gap, *k, chord), v in sorted(rub.items()):
            lo, hi = midi(k[1]) % 12, midi(k[3]) % 12
            kind = "chord" if {lo, hi} <= tones(chord) else "CHECK"
            print(f"    {kind}  {({1: 'minor 2nd', 11: 'major 7th', 13: 'minor 9th', 23: 'major 14th', 25: 'minor 16th'}).get(gap, gap)} "
                  f"{k[0]} {k[1]} / {k[2]} {k[3]} over {chord}: {len(v)}x, longest {max(v) / 59.8261:.2f} s")
        for (part, p, c), d in sorted(foreign.items()):
            print(f"    passing  {part} {p} over {c}: {len(d)}x, longest {max(d) / 59.8261:.2f} s")


if __name__ == "__main__":
    S, T, SC = compile_all()
    report(S, T, SC)
    if len(sys.argv) > 1:
        os.makedirs(sys.argv[1], exist_ok=True)
        for trk in T:
            n = trk[2] + (240 if trk[3] else FADE)
            voices, _, _ = play(S, [(trk, 0)], n)
            save(f"{sys.argv[1]}/ref_{trk[0]}.wav", render(S, voices, n))
