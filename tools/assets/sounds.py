"""Synthesised sound effects (signed 8-bit PCM).  Everything here is generated, nothing is sampled."""
import numpy as np

SR = 11025


def norm(x, peak=0.95):
    return np.clip(np.round(x / np.abs(x).max() * 127 * peak), -128, 127).astype(np.int8).tobytes()


def loopnoise(n, lo, hi, seed, tilt=0.0):
    """Band-limited noise that loops perfectly (built in the frequency domain)."""
    r = np.random.default_rng(seed)
    f = np.fft.rfftfreq(n, 1 / SR)
    a = ((f > lo) & (f < hi)) * (np.maximum(f, 20) ** -tilt)
    return np.fft.irfft(a * np.exp(1j * r.uniform(0, 2 * np.pi, len(f))), n)


HI = 22050                                                  # gunfire needs the high notes: these are played at twice the rate


def band(n, lo, hi, r, tilt=0.0):
    """Noise between two frequencies, HI rate."""
    f = np.fft.rfftfreq(n, 1 / HI)
    a = 1 / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4) * np.maximum(f, 40) ** -tilt
    x = np.fft.irfft(a * np.exp(1j * r.uniform(0, 2 * np.pi, len(f))), n)
    return x / x.std()


def shot(r, big):
    """One round fired, heard from the cockpit: the blast wave, burning gas, the airframe shaking, the breech slamming."""
    n = 5200 if big else 3000
    t = np.arange(n) / HI
    T = 0.0030 if big else 0.0011                           # length of the pressure pulse
    x = 2.2 * (1 - t / T) * np.exp(-1.6 * t / T)
    x += (1.1 if big else 0.95) * band(n, 500, 5200 if big else 7000, r) * np.exp(-t / (0.012 if big else 0.007))
    x += (0.55 if big else 0.22) * band(n, 90, 1500, r, 0.3) * np.exp(-t / (0.055 if big else 0.028))
    x += (1.5 if big else 0.45) * np.sin(2 * np.pi * (78 if big else 150) * t + 0.4) * np.exp(-t / (0.050 if big else 0.018))
    c = np.maximum(t - (0.045 if big else 0.021), 0)        # the bolt coming home
    x += (c > 0) * 0.35 * np.exp(-c / 0.0035) * (np.sin(2 * np.pi * 2150 * c) + 0.7 * np.sin(2 * np.pi * 3480 * c) + 0.5 * band(n, 1500, 8000, r))
    return x * (1.35 if big else 0.62) * r.uniform(0.85, 1.12)


def squash(x, drive):
    """Loud things are never clean: rounds off the peaks, which also makes room for the rest."""
    x = x - x.mean()
    return np.tanh(x / np.percentile(np.abs(x), 97) * drive)


def crisp(x, gain=1.6, corner=1200):
    """Lifts the high notes: it is the crack that says 'gun', and the console's little speakers have no bass to speak of."""
    f = np.fft.rfftfreq(len(x), 1 / HI)
    return np.fft.irfft(np.fft.rfft(x) * (0.45 + gain * f ** 2 / (f ** 2 + corner ** 2)), len(x))


def guns():
    """Eight .303 Brownings at about 1150 rounds a minute each and two 20 mm cannon at 620, none of them in step.  Loops."""
    r, n = np.random.default_rng(303), int(HI * 1.55)
    x = np.zeros(n)
    def fire(rounds, phase, big):
        for k in range(rounds):
            w = shot(r, big)
            i = int((k + phase + r.normal(0, 0.02)) / rounds * n)
            np.add.at(x, (i + np.arange(len(w))) % n, w)
    for g in range(8):
        fire(29 + (g % 3), r.random(), False)
    fire(16, 0.0, True)
    fire(17, 0.45, True)
    return squash(crisp(x, 0.95), 0.95)


def guns_tail():
    """The last rounds, and the noise rolling away."""
    r, n = np.random.default_rng(304), int(HI * 0.85)
    x, t = np.zeros(n), np.arange(n) / HI
    for k in range(5):
        w, i = shot(r, k in (0, 3)), int(HI * 0.011 * k)
        x[i:i + len(w)] += w[:n - i]
    x += 0.75 * band(n, 110, 1100, r, 0.35) * np.minimum(1, t * 60) * np.exp(-t / 0.17)
    x += 0.25 * band(n, 600, 3000, r) * np.minimum(1, t * 60) * np.exp(-t / 0.07)
    return squash(crisp(x, 0.9), 1.0) * np.minimum(1, (t[-1] - t) * 12)


def strike():
    """A round going through thin metal some way off: a crack, a tinny clang that dies at once, bits flying."""
    r, n = np.random.default_rng(305), 3400
    t = np.arange(n) / HI
    x = 2.0 * band(n, 900, 7500, r) * np.exp(-t / 0.0035) + 0.55 * band(n, 300, 3000, r) * np.exp(-t / 0.022)
    for f, a, d in ((1130, .5, .016), (1870, .6, .012), (2690, .5, .010), (3910, .35, .008), (5230, .2, .006)):
        x += a * np.sin(2 * np.pi * f * t + r.uniform(0, 6)) * np.exp(-t / d)
    return squash(x, 0.9) * np.minimum(1, (t[-1] - t) * 60)


def struck():
    """Being hit: a bang on the airframe right behind the seat, the skin ringing, a rattle."""
    r, n = np.random.default_rng(306), 7600
    t = np.arange(n) / HI
    x = 1.8 * band(n, 200, 6500, r) * np.exp(-t / 0.006) + 1.6 * np.sin(2 * np.pi * (165 * t - 260 * t * t)) * np.exp(-t / 0.045)
    x += 0.7 * band(n, 120, 1800, r, 0.3) * np.exp(-t / 0.05)
    for f, a, d in ((410, .6, .05), (743, .5, .04), (1290, .4, .03), (2210, .3, .018)):
        x += a * np.sin(2 * np.pi * f * t + r.uniform(0, 6)) * np.exp(-t / d)
    for i in (1500, 2250, 3350):
        k = np.maximum(t - i / HI, 0)
        x += (k > 0) * 0.35 * band(n, 1200, 6000, r) * np.exp(-k / 0.004)
    return squash(crisp(x, 1.0), 1.0) * np.minimum(1, (t[-1] - t) * 30)


def passing():
    """A round going by: the snap of its shock wave, then the air closing behind it."""
    r, n = np.random.default_rng(307), 4400
    t = np.arange(n) / HI
    x = np.zeros(n)
    m = 26                                                  # the snap: up, straight down through zero, back
    x[:m] = 2.6 * np.linspace(1, -1, m)
    x += 0.9 * band(n, 1500, 8000, r) * np.exp(-t / 0.004)
    f = 900 + 3600 * np.exp(-t / 0.045)                     # a falling hiss
    x += 0.55 * np.sin(2 * np.pi * np.cumsum(f) / HI + 1.5 * np.cumsum(band(n, 50, 900, r)) / 40) * np.exp(-t / 0.04)
    x += 0.35 * band(n, 700, 4000, r) * np.exp(-t / 0.05)
    return squash(x, 0.8) * np.minimum(1, (t[-1] - t) * 40)


def foe_guns():
    """Someone else's burst, heard across the sky: the high notes are lost on the way, the thumping of the cannon carries."""
    r, n = np.random.default_rng(308), int(HI * 1.05)
    x, t = np.zeros(n), np.arange(n) / HI
    for rate, a, big in ((17.5, .5, False), (18.6, .5, False), (8.8, 1, True)):
        for k in np.arange(r.random() / rate, 0.78, 1 / rate):
            w, i = shot(r, big) * a, int(HI * k)
            x[i:i + len(w)] += w[:n - i]
    f = np.fft.rfftfreq(n, 1 / HI)
    x = np.fft.irfft(np.fft.rfft(x) / (1 + (f / 2100) ** 2), n)
    x += 0.10 * band(n, 120, 700, r, 0.3) * np.minimum(1, t * 8) * np.exp(-np.maximum(t - 0.76, 0) / 0.09)
    return squash(x, 0.9) * np.minimum(1, (t[-1] - t) * 12)


def engine(n, cycles, cyl, sharp, rough, seed):
    """One loop = `cycles` crank cycles; each has `cyl` firing pulses with slightly different strength."""
    r = np.random.default_rng(seed)
    t = np.arange(n) / n * cycles
    x = np.zeros(n)
    amp = 1 + rough * r.uniform(-1, 1, cyl)
    for k in range(cyl):
        ph = (t - k / cyl) % 1.0
        x += amp[k] * np.exp(-ph * sharp) * np.sin(2 * np.pi * ph * cyl * 1.5)
    x += 0.25 * np.sin(2 * np.pi * t * cyl) + 0.18 * np.sin(2 * np.pi * t * 2)
    f = np.fft.rfft(x)
    f[int(n * 0.36):] = 0
    f[0] = 0
    x = np.fft.irfft(f, n)
    nz = loopnoise(n, 60, 1800, seed + 1, 0.5)
    return x / np.abs(x).max() + 0.16 * nz / np.abs(nz).max()


def turbofan():
    """Jet engines from inside the cabin (loop): a steady rush, a low rumble, and the whine of the fan on top."""
    n = 8192
    t = np.arange(n) / SR
    x = loopnoise(n, 90, 3200, 50, 0.75)
    x = x / x.std() + 0.55 * (lambda q: q / q.std())(loopnoise(n, 35, 160, 51, 0.2))
    beat = 1 + 0.18 * np.sin(2 * np.pi * t * SR / n) + 0.12 * np.sin(4 * np.pi * t * SR / n + 1)
    for cyc, a in ((586, .30), (589, .22), (1171, .10), (306, .16), (1757, .04)):      # whole cycles per loop; the pair beats slowly
        x += a * np.sin(2 * np.pi * cyc * np.arange(n) / n + cyc) * beat
    return np.tanh(x * 0.42)


def burner():
    """A fighter's engines (loop): the same rush, torn up by the slow, uneven crackle of the reheat."""
    n = 8192
    k = np.arange(n) / n
    x = loopnoise(n, 60, 3600, 52, 0.55)
    low = loopnoise(n, 28, 210, 53, 0.35)
    swell = loopnoise(n, 6, 34, 54, 0.0)
    x = x / x.std() * (1 + 0.42 * np.clip(swell / swell.std(), -1.6, 1.9)) + 1.15 * low / low.std()
    for cyc, a in ((746, .14), (751, .12), (1495, .05)):
        x += a * np.sin(2 * np.pi * cyc * k)
    return np.tanh(x * 0.46)


def build(write):
    # name: (samples, loop) - order matches the enum in source/audio.h
    n = 2048
    s = [
        engine(n, 4, 4, 9, 0.18, 1),                    # flat-four
        engine(n, 6, 4, 14, 0.35, 5),                   # Rotax/Gipsy: rattlier
        engine(n * 2, 5, 12, 20, 0.30, 9),              # V12
        loopnoise(8192, 120, 2600, 3, 0.8),             # wind
        loopnoise(4096, 40, 420, 4, 0.3),               # ground rumble
    ]
    t = np.arange(4000) / SR
    s.append((loopnoise(4000, 700, 3800, 6) * np.exp(-t * 9) + 0.02 * np.sin(2 * np.pi * 1700 * t) * np.exp(-t * 7)))     # tyre chirp
    r = np.random.default_rng(8)
    t = np.arange(14000) / SR
    s.append(r.normal(size=14000) * np.exp(-t * 3.5) * 0.6 + np.sin(2 * np.pi * 55 * t * np.exp(-t)) * np.exp(-t * 3))    # crash
    t = np.arange(2048) / SR
    s.append(np.sign(np.sin(2 * np.pi * 440.0 * np.round(2048 / SR * 440) / (2048 / SR * 440) * t)) * 0.6)                # stall horn (loop)
    t = np.arange(900) / SR
    s.append(np.sin(2 * np.pi * 1250 * t) * np.exp(-t * 60))                                                             # menu tick
    t = np.arange(5200) / SR
    s.append((np.sin(2 * np.pi * 880 * t) + np.sin(2 * np.pi * 1320 * t) * (t > 0.12)) * np.exp(-t * 6))                  # chime
    t = np.arange(3300) / SR
    s.append(np.sin(2 * np.pi * (70 + 30 * np.sin(t * 40)) * t) * np.minimum(1, np.minimum(t * 40, (0.299 - t) * 40)) + 0.3 * loopnoise(3300, 200, 900, 12) / 0.02 * 0.02)  # motor
    s += [guns(), strike()]
    n = 13000
    t = np.arange(n) / SR                                   # an explosion some way off
    nz = loopnoise(n, 30, 520, 24, 0.6)
    s.append(np.minimum(1, t * 90) * (nz / np.abs(nz).max() * np.exp(-t * 3.2) + 0.7 * np.sin(2 * np.pi * (48 * t - 9 * t * t)) * np.exp(-t * 4)))
    s.append(struck())
    n = 12000                                               # rain on the canopy (loop): a soft hiss with drops in it
    r = np.random.default_rng(41)
    nz, x = loopnoise(n, 500, 3200, 42, 0.7), np.zeros(n)
    drop = np.exp(-np.arange(160) / SR * 260) * np.sin(2 * np.pi * 900 * np.arange(160) / SR)
    for k in r.integers(0, n, 420):
        x[(k + np.arange(160)) % n] += drop * r.uniform(0.1, 0.6)
    s.append(nz / np.abs(nz).max() + 0.8 * x)
    s += [guns_tail(), passing(), foe_guns()]
    n = 2600                                                # the radio opening up: a short, soft rush of air with a click at each end
    t, r = np.arange(n) / HI, np.random.default_rng(309)
    x = 0.5 * band(n, 700, 2600, r) * np.minimum(1, t * 300) * np.minimum(1, (t[-1] - t) * 60)
    x[:60] += 1.2 * np.hanning(60) * np.sin(np.arange(60) * 0.35)
    s.append(squash(x, 0.7))
    n = int(HI * 0.16)                                      # a camera: the mirror goes up, the shutter runs, the mirror comes down
    r, x = np.random.default_rng(310), np.zeros(n)
    for at, a, lo, hi in ((0.0, 1.0, 500, 3500), (0.018, 0.5, 1500, 6000), (0.085, 0.8, 400, 2800)):
        i = int(at * HI); k = n - i; e = np.arange(k) / HI
        x[i:] += a * band(k, lo, hi, r) * np.exp(-e / 0.007) * np.minimum(1, e * 3000)
    s.append(squash(x, 0.9))
    s += [turbofan(), burner()]
    import struct
    head, body = struct.pack("<I", len(s)), b""
    for x in s:
        d = norm(np.asarray(x, float))
        d += b"\0" * (-len(d) & 3)
        head += struct.pack("<II", len(body), len(d))
        body += d
    write("sounds.bin", head + body)
