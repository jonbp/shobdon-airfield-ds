"""Synthesised instruments for the music, as IMA-ADPCM samples the DS plays in hardware.  Nothing here is recorded or downloaded.

The DS mixer has no interpolation: a channel repeats or skips samples to change pitch, which adds hiss and whistles unless the
channel's rate divides the mixer rate exactly.  So every melodic note has a sample of its own that plays at 1/2 of the mixer rate
(timer 1024) or at the full rate (timer 512).  Only the bass, where the error is some 42 dB down, is bent to pitch.
"""
import numpy as np

CLOCK = 16756991                                # sound timer clock, Hz
MIX = CLOCK / 512                               # the mixer output rate, 32728 Hz
FS = MIX / 2                                    # the rate most samples are made for
TICK = 560190 / 1024                            # mixer samples in one video frame (one sequencer tick)
NAMES = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}


def midi(name):
    """'F#4' -> 66 (A4 = 69 = 440 Hz)"""
    return NAMES[name[0]] + {"#": 1, "b": -1}.get(name[1], 0) + 12 * (int(name[-1]) + 1)


def hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)


def rate_arg(timer):
    """The `freq` argument that makes libnds program exactly this timer value."""
    n = round(CLOCK / timer)
    for f in (n, n + 1, n - 1, n + 2, n - 2):
        if (CLOCK + (f + 1) // 2) // f == timer:
            return f
    raise ValueError(timer)


# ---------------------------------------------------------------- voices
def _rise(n, secs, fs):
    """Raised-cosine attack: starts from silence, no click."""
    t = np.arange(n) / fs / secs
    return np.where(t < 1, 0.5 - 0.5 * np.cos(np.pi * np.minimum(t, 1)), 1.0)


def _tail(n, part):
    """Fade the last `part` of a one-shot to nothing."""
    k = int(n * part)
    e = np.ones(n)
    e[-k:] = 0.5 + 0.5 * np.cos(np.pi * np.arange(1, k + 1) / k)
    return e


def _hum(n, lo, hi, fs, seed):
    """Band-limited noise with period n and unit rms."""
    r = np.random.default_rng(seed)
    f = np.fft.rfftfreq(n, 1 / fs)
    a = np.exp(-(np.log(np.maximum(f, 1) / np.sqrt(lo * hi)) / np.log(hi / lo) * 1.7) ** 2)
    a[0] = 0
    x = np.fft.irfft(a * np.exp(1j * r.uniform(0, 2 * np.pi, len(f))), n)
    return x / np.sqrt((x ** 2).mean())


def keys(note, fs):
    """Felt electric piano: a rounded attack, a few partials that die away faster the higher they are, a slow detuned double."""
    f = hz(note)
    n = int(1.38 * (146.8 / f) ** 0.40 * fs) & ~7
    t = np.arange(n) / fs
    x = np.zeros(n)
    for k, amp, tau in ((1, 1.0, 0.80), (2, 0.50, 0.50), (3, 0.24, 0.32), (4, 0.12, 0.18), (5, 0.05, 0.12), (6, 0.03, 0.08)):
        for cents, part in ((-2.6, 0.45), (2.2, 0.55)):
            x += amp * part * np.exp(-t / (tau * (196 / f) ** 0.35)) * np.sin(2 * np.pi * k * f * 2 ** (cents / 1200) * t + 0.4 * (k > 1))
    x += 0.05 * _hum(n, 250, 800, fs, note) * np.exp(-t / 0.012)                                    # the soft knock of the hammer
    return x * _rise(n, 0.0055, fs) * _tail(n, 0.35), None


def bass(note, fs):
    """Round plucked bass; the second and third partials carry it on the DS's little speakers."""
    f = hz(note)
    n = int(1.36 * fs) & ~7
    t = np.arange(n) / fs
    x = np.zeros(n)
    for k, amp, tau in ((1, 1.0, 0.75), (2, 0.70, 0.55), (3, 0.40, 0.36), (4, 0.17, 0.24), (5, 0.08, 0.16), (6, 0.03, 0.10)):
        x += amp * np.exp(-t / tau) * np.sin(2 * np.pi * k * f * t + 0.7 * (k > 1))
    return x * _rise(n, 0.012, fs) * _tail(n, 0.40), None


def _loop(f, secs, spread, fs):
    """A loop length (multiple of 8 samples) close to `secs` that holds a whole number of cycles of f; returns (n, cycles)."""
    best = None
    for n in range(int(secs * (1 - spread) * fs) & ~7, int(secs * (1 + spread) * fs), 8):
        c = round(f * n / fs)
        err = abs(1200 * np.log2(c * fs / n / f))
        if best is None or err < best[0]:
            best = (err, n, c)
    assert best[0] < 1.0, "loop out of tune"
    return best[1:]


def flute(note, fs):
    """Breathy wooden flute: soft start a touch flat, vibrato that arrives late, then one vibrato cycle as the loop."""
    f = hz(note)
    n, cyc = _loop(f, 0.200, 0.10, fs)
    a = int(0.22 * fs) & ~7
    i = np.arange(-a, n)                        # 0 = loop start
    f = cyc * fs / n
    t = (i + a) / fs
    grow = np.clip((t - 0.06) / 0.16, 0, 1) ** 1.5
    vib = np.sin(2 * np.pi * i / n)
    inst = f * (1 + 0.0036 * grow * vib - 0.010 * np.exp(-t / 0.028))
    ph = np.cumsum(inst) / fs
    ph = 2 * np.pi * (ph - ph[a])
    soft = min(1.0, (587 / f) ** 0.8)           # rounder as it goes up
    x = np.zeros(len(i))
    for k, amp, late in ((1, 1.0, 0.0), (2, 0.20 * soft, 0.02), (3, 0.085 * soft, 0.035), (4, 0.02 * soft, 0.05)):
        x += amp * (1 + 0.05 * k * grow * vib) * _rise(len(i), 0.060 + late, fs) * np.sin(k * ph + 0.5 * k)
    breath = np.resize(_hum(n, max(500, f), 2300, fs, note), len(i))
    breath = np.roll(breath, a % n)             # the loop has to end where it began
    x += breath * (0.008 + 0.030 * _rise(len(i), 0.02, fs) * np.exp(-t / 0.05))
    return x * _rise(len(i), 0.03, fs), a


def pad(note, fs):
    """Warm string pad.  Every partial drifts a few cents sharp and flat once per loop, each at its own point in the cycle, so
    the tone moves like a small section playing together without pulsing in loudness."""
    f = hz(note)
    n, cyc = _loop(f, 0.52, 0.05, fs)
    f = cyc * fs / n
    w = 2 * np.pi * np.arange(n) / n
    r = np.random.default_rng(note)
    x = np.zeros(n)
    for k in range(1, 12):
        if k * f > 3000:
            break
        amp = k ** -1.15 / (1 + (k * f / 900) ** 2.6)
        x += amp * np.sin(k * cyc * w + 2.2 * k * k + 0.42 * k ** 0.6 * np.sin(w + r.uniform(0, 2 * np.pi)))
    return np.roll(x, -int(np.abs(x).argmin())), 0


# ---------------------------------------------------------------- IMA-ADPCM
STEP = np.array([min(32767, v) for v in (
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209,
    230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749,
    3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767)])
NEXT = np.array([-1, -1, -1, -1, 2, 4, 6, 8])
DIFF = np.array([[(1 - 2 * (c >> 3)) * ((s >> 3) + (s >> 2) * (c & 1) + (s >> 1) * (c >> 1 & 1) + s * (c >> 2 & 1)) for c in range(16)] for s in STEP])
HOP = np.array([[min(88, max(0, i + NEXT[c & 7])) for c in range(16)] for i in range(89)])


def encode(samples, loops, beam=24):
    """Encode many samples at once with a beam search (a few dB cleaner than the usual greedy encoder).
    loops[i] is the loop start or None.  Returns [(bytes with the 4-byte DS header, decoded samples)]."""
    init = np.array([[round(x[0]) if loop == 0 else 0] for x, loop in zip(samples, loops)])     # predictor in the header
    S, N = len(samples), max(map(len, samples)) + 8
    X = np.zeros((N, S, 1))
    for s, (x, loop) in enumerate(zip(samples, loops)):
        assert len(x) % 8 == 0 and np.abs(x).max() < 32000 and not (loop or 0) % 8
        X[:len(x), s, 0] = x
        if loop is not None:                    # past the end: more of the loop, so the last samples are judged in context
            X[len(x):, s, 0] = np.resize(x[loop:], N - len(x))
    idx = np.tile(np.linspace(0, 60, beam).astype(int), (S, 1))
    first = idx.copy()
    val, cost = np.repeat(init, beam, 1), np.zeros((S, beam))
    back, code = np.zeros((N, S, beam), np.uint8), np.zeros((N, S, beam), np.uint8)
    rows = np.arange(S)[:, None]
    for i in range(N):
        v = np.clip(val[..., None] + DIFF[idx], -32767, 32767).reshape(S, -1)
        c = np.repeat(cost, 16, 1) + (v - X[i]) ** 2
        k = np.argpartition(c, beam, 1)[:, :beam]
        code[i], back[i] = k & 15, k >> 4
        val, cost, idx = v[rows, k], c[rows, k], HOP[idx[rows, k >> 4], k & 15]
        cost -= cost.min(1, keepdims=True)
        o = np.argsort(cost, 1)                 # drop all but the cheapest of any states that have become identical
        key = (val * 128 + idx)[rows, o]
        j = np.argsort(key, 1, kind="stable")
        o, key = o[rows, j], key[rows, j]
        cost[rows, o[:, 1:]] += (key[:, 1:] == key[:, :-1]) * 1e12
    out = []
    for s, x in enumerate(samples):
        b = int(cost[s].argmin())
        nib = np.zeros(N, np.uint8)
        for i in range(N - 1, -1, -1):
            nib[i] = code[i, s, b]
            b = back[i, s, b]
        nib, start = nib[:len(x)], int(first[s, b])
        v = int(init[s, 0])
        out.append(((start << 16 | v & 0xFFFF).to_bytes(4, "little") + (nib[0::2] | nib[1::2] << 4).astype(np.uint8).tobytes(), decode(nib, v, start)))
    return out


def decode(nib, v, idx):
    y = np.zeros(len(nib))
    for i, c in enumerate(nib):
        v = max(-32767, min(32767, v + int(DIFF[idx, c])))
        idx = HOP[idx, c]
        y[i] = v
    return y


PEAK = 0.94                                     # of full scale, for the loudest note of each instrument
# instrument: generator, then in ticks: attack (0: it is in the sample), release, and how long a held note would take to run out of breath
KIT = {"keys": (keys, 0, 14, 0), "bass": (bass, 0, 12, 0), "flute": (flute, 0, 9, 270), "pad": (pad, 34, 26, 1000)}


def source(inst, pitch):
    """Which sample plays this pitch: (note it is made for, timer it is made for, timer to play it at)."""
    if inst == "bass":                          # three notes, bent up to three semitones
        root = min((midi("E2"), midi("A2"), midi("C#3")), key=lambda r: (abs(r - pitch), r))
        return root, 1536, round(1536 * 2 ** ((root - pitch) / 12))
    if inst == "keys" and pitch >= midi("D4"):  # the lower octave's samples at twice the rate
        return pitch - 12, 1024, 512
    if inst == "flute" and pitch >= midi("C#5"):    # the half rate leaves a faint image near 16 kHz: avoid it where it is strongest
        return pitch, 512, 512
    return pitch, 1024, 1024
