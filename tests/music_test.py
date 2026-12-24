#!/usr/bin/env python3
"""Plays the game in headless melonDS, records all the music and checks the recordings against the written score.

    tools/.venv/bin/python tests/music_test.py            record and check (about a minute)
    tools/.venv/bin/python tests/music_test.py --again    check the recordings already in build/music

The checks listen to the audio only: which pitch is really the strongest where the score has a note, and when notes really begin.
To show that they can fail, the same checks are run on renders with deliberate faults (three octaves low, a semitone sharp, slow).
"""
import concurrent.futures as cf
import os
import re
import subprocess
import sys

import emulator
import wave

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
OUT = ROOT + "/build/music"
sys.path[:0] = [ROOT + "/tools/assets", ROOT + "/tests"]
import music  # noqa: E402
import scenarios  # noqa: E402

VBL = 59.8261
# the tune this replaced (two square waves), measured by loudness() on a 30 s recording
OLD = dict(rms=-16.1, centroid=901, above4k=-14.9, burst=-27.2)

LEN = {n: music.read(n)[1] for n in music.PIECES}
BUSY = "".join(f"press {k}\nwait {w}\n" for k, w in [("UP", 9), ("UP", 6), ("UP", 5), ("UP", 5), ("UP", 5), ("UP", 5)]          # to the Aircraft row
               + [("RIGHT", 45)] * 8 + [("DOWN", 6)] + [("RIGHT", 45)] * 10 + [("DOWN", 6), ("DOWN", 6)] + [("RIGHT", 30)] * 6 + [("UP", 5)] * 3 + [("LEFT", 25)] * 14)
FLIGHT = scenarios.start(2, 1, 0, 1) + "peek sounding 4 in_flight\n"          # on final approach at Shobdon


def rec(name, piece, frames, then=""):
    return f"echo rec\nwav {name}\nuntil mCur 4 == {list(music.PIECES).index(piece)} 3000\necho start\n{then}wait {frames}\nendwav\n"


SCRIPTS = {
    "title": "wait 1\n" + rec("title", "title", LEN["title"] + 700),
    "menu": FLIGHT + "press START\nwait 8\ntouch 128 175\nwait 8\ntouch 128 175\n" + rec("menu", "menu", LEN["menu"] + 300),
    # loading scenery all the time: from the title into the menu, then one aircraft, airfield and sky after another
    "busy": "wait 400\npress START\n" + rec("busy", "menu", 1, "until g_state 4 == 1 900\n" + BUSY)
            + "peek setup+4 4 aircraft\npeek setup+8 4 airfield\npeek dbgMusic+4 4 worst_us\n",
    "good": FLIGHT + "wait 200\n" + scenarios.land(1, 0, 1) + rec("good", "good", 420) + "peek sounding 4 after_cue\npeek result+4 4 stars\n",
    "poor": FLIGHT + "hold UP\nuntil fl+200 4 != 0 3000\nwait 60\nrel\n" + rec("poor", "poor", 540) + "peek sounding 4 after_cue\n",
    "switch": "wait 900\npoke optMusic 1 0\nwait 10\nwav off\nwait 120\nendwav\npeek sounding 4 when_off\npoke optMusic 1 1\nwav on\nwait 200\nendwav\n"
              "peek mPos 4 resumed_at\npress START\nuntil g_state 4 == 1 900\nwait 200\npress START\nuntil g_state 4 == 2 900\npeek sounding 4 in_flight\n",
}


def record(name):
    open(f"{OUT}/{name}.txt", "w").write(SCRIPTS[name])
    p = emulator.run([ROOT + "/build/dsrun", ROOT + "/ShobdonAirfieldDS.nds", f"{OUT}/{name}.txt", OUT, "--elf", ROOT + "/build/ShobdonAirfieldDS.elf", "--jit",
                        "--fast"], 300)
    open(f"{OUT}/{name}.log", "w").write(p.stdout + p.stderr)
    return p.returncode


def load(path):
    with wave.open(path) as w:
        return np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, 2) / 32768, w.getframerate()


# ---------------------------------------------------------------- listening
def strongest(x, r, lo, hi):
    """Frequency of the strongest partial between lo and hi Hz."""
    n = 1 << 17
    X = np.abs(np.fft.rfft(x * np.hanning(len(x)), n))
    a, b = int(lo * n / r), int(hi * n / r)
    k = a + int(X[a:b].argmax())
    y0, y1, y2 = np.log(X[k - 1:k + 2] + 1e-12)
    return (k + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2 - 1e-12)) * r / n


def onset(x, r, f, t, reach=0.13):
    """When the partial at f Hz comes in, searching around time t."""
    a = max(0, int((t - reach - 0.03) * r))
    s = x[a:int((t + reach + 0.03) * r)]
    w = int(0.05 * r)
    e = np.abs(np.convolve(s * np.exp(-2j * np.pi * f * np.arange(len(s)) / r), np.hanning(w), "same"))
    d = int(0.012 * r)
    return (a + d / 2 + int((e[d:] - e[:-d]).argmax())) / r


def listen(x, r, notes, start, length, laps=2):
    """Compare a recording (mono) with the score.  Returns a dict of findings."""
    x = x.mean(1)
    tune, bass, when = [], [], []
    for lap in range(laps):
        for n in notes:
            t = start + (n.t + lap * length) / VBL
            long = n.part == "flute" and n.dur >= 2 * music.EIGHTH - 4
            if not (long or n.part == "bass") or t + 0.6 > len(x) / r:
                continue
            f = music.I.hz(n.pitch)
            secs = min(n.dur / VBL, 0.6)
            seg = x[int((t + 0.10) * r):int((t + secs) * r)]
            heard = strongest(seg, r, 250, 1700) if long else strongest(seg, r, 60, 160)
            (tune if long else bass).append(1200 * np.log2(heard / f))
            when.append((n.t + lap * length, onset(x, r, f, t)))
    when = np.array(when)
    beat, first = np.polyfit(when[:, 0] / VBL, when[:, 1], 1)
    late = when[:, 1] - np.polyval((beat, first), when[:, 0] / VBL)
    late -= np.median(late)
    ok = lambda c: float(np.mean(np.abs(c) < 25)) if len(c) else 1.0        # noqa: E731
    return dict(tune=ok(tune), bass=ok(bass), n=len(tune) + len(bass), cents=float(np.median(np.abs(tune + bass))), tempo=(1 / beat - 1) * 100,
                spread=float(np.quantile(np.abs(late), 0.9)) * 1000)


def right(d):
    return d["tune"] >= 0.95 and d["bass"] >= 0.95 and abs(d["tempo"]) < 0.3 and d["spread"] < 34


def loudness(x, r):
    """Level, brightness and the loudest 4 ms burst between 4 and 7 kHz, where a click shows and this music has nothing."""
    m, n = x.mean(1), 8192
    P = sum(np.abs(np.fft.rfft(m[i:i + n] * np.hanning(n))) ** 2 for i in range(0, len(m) - n, n // 2))
    f = np.fft.rfftfreq(n, 1 / r)
    P = P * (f > 20)
    X, g = np.fft.rfft(m), np.fft.rfftfreq(len(m), 1 / r)
    X[(g < 4000) | (g > 7000)] = 0
    y, k = np.fft.irfft(X, len(m)), int(r * 0.004)
    e = np.sqrt((y[:len(y) // k * k].reshape(-1, k) ** 2).mean(1))
    db = lambda v: 20 * np.log10(v + 1e-9)                                  # noqa: E731
    return dict(rms=db(np.sqrt((x ** 2).mean())), centroid=(P * f).sum() / P.sum(), above4k=db(np.sqrt(P[f > 4000].sum() / P.sum())),
                burst=db(e.max()), at=e.argmax() * 0.004, peak=np.abs(x).max(), dc=np.abs(x.mean(0)).max())


# ---------------------------------------------------------------- the checks
fails = 0


def check(ok, text):
    global fails
    fails += not ok
    print(("ok    " if ok else "FAIL  ") + text, flush=True)


def faults():
    """The same checks must reject wrong music."""
    samples, tracks, scores = music.compile_all()
    trk = tracks[0]
    short = 14 * music.BAR
    voices, _, _ = music.play(samples, [(trk, 0)], short)
    notes = [n for n in scores["title"][0] if n.t < short - 60]
    for text, factor, rate, want in (("as written", 1, 1, True), ("three octaves low", 8, 1, False), ("a semitone sharp", 2 ** (-1 / 12), 1, False),
                                     ("2% slow, in tune", 1.02 ** -1, 1.02, False)):
        bad = [dict(s, timer=s["timer"] * factor) for s in samples]
        x = music.render(bad, voices, short)
        d = listen(x, music.I.MIX / rate, notes, 0, short, 1)
        check(right(d) == want, f"score rendered {text}: {'accepted' if right(d) else 'rejected'} (tune {d['tune']:.0%}, bass {d['bass']:.0%}, tempo {d['tempo']:+.2f}%)")


def main():
    os.makedirs(OUT, exist_ok=True)
    if "--again" not in sys.argv:
        with cf.ThreadPoolExecutor(4) as ex:
            for name, code in zip(SCRIPTS, ex.map(record, SCRIPTS)):
                if code:
                    check(False, f"{name}: emulator exit {code}")
    log = {n: open(f"{OUT}/{n}.log").read() for n in SCRIPTS}
    val = {n: {k: float(v) for k, v in re.findall(r"\] (\w+) = (\S+)", log[n])} for n in SCRIPTS}
    for n in SCRIPTS:
        check("TIMEOUT" not in log[n] and "FAILED" not in log[n], f"{n}: script ran through")
    faults()

    for name in ("title", "menu", "good", "poor", "busy"):
        x, r = load(f"{OUT}/{name}.wav")
        piece = "menu" if name == "busy" else name
        notes, length = music.read(piece)
        at = [int(re.search(rf"\[(\d+)\] {w}", log[name])[1]) for w in ("rec", "start")]
        start = (at[1] - at[0] - 1) / VBL
        d = listen(x, r, notes, start, length, 2 if music.PIECES[piece][1] else 1)
        check(right(d), f"{name}: {d['n']} notes heard, tune {d['tune']:.0%} and bass {d['bass']:.0%} at the written pitch (typically {d['cents']:.1f} cents off), "
              f"tempo {d['tempo']:+.2f}%, 90% of notes within {d['spread']:.0f} ms of the beat")
        if name == "busy":
            continue
        q = loudness(x, r)
        check(q["centroid"] < 0.7 * OLD["centroid"] and q["above4k"] < OLD["above4k"] - 12, f"{name}: spectral centroid {q['centroid']:.0f} Hz (old tune {OLD['centroid']}), "
              f"energy above 4 kHz {q['above4k']:.1f} dB ({OLD['above4k']})")
        if name in ("title", "menu"):                                       # the cues share their recording with the chime and tyres
            check(q["burst"] < -46, f"{name}: no clicks, loudest 4-7 kHz burst {q['burst']:.1f} dBFS at {q['at']:.2f} s ({OLD['burst']})")
        check(q["peak"] < 0.9 and q["dc"] < 0.002 and -26 < q["rms"] < -16, f"{name}: peak {q['peak']:.2f}, DC {q['dc']:.5f}, level {q['rms']:.1f} dBFS ({OLD['rms']})")

    check(val["busy"]["aircraft"] != 1 and val["busy"]["airfield"] != 0, "busy: aircraft and airfield were changed while recording")
    print(f"      busy: slowest musicTick {val['busy']['worst_us']:.0f} us")
    check(val["good"]["stars"] > 0 and val["good"]["in_flight"] == 0 and val["switch"]["in_flight"] == 0, "no music channel sounding in flight")
    check(val["good"]["after_cue"] == 0 and val["poor"]["after_cue"] == 0, "cues end by themselves")
    off, on = (20 * np.log10(np.sqrt((load(f"{OUT}/{n}.wav")[0] ** 2).mean()) + 1e-6) for n in ("off", "on"))
    check(off < -80 and on > -30, f"optMusic: {off:.0f} dBFS when off, {on:.0f} dBFS when on again")
    print("music ok" if not fails else f"{fails} music checks failed")
    return fails


if __name__ == "__main__":
    sys.exit(main() > 0)
