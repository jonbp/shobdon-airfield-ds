"""Original poster capitals for the wordmark, drawn as geometry (no font file).

Heavy geometric caps on a 100-unit cap height: true-circle bowls, a low bar on the A and a
low-slung waist, in the spirit of 1930s-50s British travel posters.
"""
import math

import numpy as np
from PIL import Image, ImageDraw

SS = 8          # raster units per design unit
ST = 23         # vertical stem
BAR = 19        # horizontal stroke
WIDTH = dict(S=69, H=76, O=98, B=68, D=84, N=80, A=88, I=ST, R=72, F=56, E=58, L=55)
_cache = {}


class G:
    def __init__(self, w):
        self.w = w
        self.im = Image.new("L", (int(w * SS), 100 * SS), 0)
        self.d = ImageDraw.Draw(self.im)

    def poly(self, pts, v=255):
        self.d.polygon([(x * SS, y * SS) for x, y in pts], fill=v)

    def box(self, x0, y0, x1, y1, v=255):
        self.d.rectangle([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=v)

    def ell(self, x0, y0, x1, y1, v=255):
        self.d.ellipse([x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1], fill=v)

    def bowl(self, y0, y1, x1, v=255, x0=0):
        """D-shape: straight left edge at x0, half-round right edge reaching x1."""
        r = (y1 - y0) / 2
        rx = min(r * 1.02, x1 - x0)
        self.box(x0, y0, x1 - rx, y1, v)
        t = np.linspace(-math.pi / 2, math.pi / 2, 90)
        self.poly([(x1 - rx, y0)] + [(x1 - rx + rx * math.cos(a), (y0 + y1) / 2 + r * math.sin(a)) for a in t] + [(x1 - rx, y1)], v)


def _s(g):
    w = g.w
    top, bot = 45.5, 54.5                      # diameters measured on the spine
    h = BAR
    r1, r2 = (50 + h / 2 - 1.5 - h) / 2, (50 + h / 2 + 1.5 - h) / 2
    c1, c2 = h / 2 + r1, 100 - h / 2 - r2
    rx1, rx2 = w / 2 - ST / 2 - 1.5, w / 2 - ST / 2
    cx = w / 2
    a = np.radians(np.linspace(-28, -270, 90))      # upper bowl: right terminal, over the top, to the waist
    b = np.radians(np.linspace(-90, 152, 90))       # lower bowl: waist, right, bottom, left terminal
    pts = [(cx + rx1 * math.cos(t), c1 + r1 * math.sin(t), t) for t in a]
    pts += [(cx + rx2 * math.cos(t), c2 + r2 * math.sin(t), t) for t in b[1:]]
    p = np.array([(x, y) for x, y, _ in pts])
    d = np.gradient(p, axis=0)
    n = np.stack([-d[:, 1], d[:, 0]], 1)
    n /= np.hypot(n[:, 0], n[:, 1])[:, None]
    wd = np.array([h + (ST - h) * math.cos(t) ** 2 for *_, t in pts])[:, None] / 2
    g.poly([tuple(q) for q in np.vstack([p + n * wd, (p - n * wd)[::-1]])])


def _draw(ch):
    w = WIDTH[ch]
    g = G(w)
    if ch == "S":
        _s(g)
    elif ch == "H":
        g.box(0, 0, ST, 100); g.box(w - ST, 0, w, 100); g.box(0, 42, w, 42 + BAR)
    elif ch == "O":
        g.ell(0, -1, w, 101); g.ell(ST, BAR - 1, w - ST, 101 - BAR, 0)
    elif ch == "D":
        g.bowl(0, 100, w); g.bowl(BAR, 100 - BAR, w - ST, 0, ST)
    elif ch == "B":
        m = 45
        g.bowl(m, 100, w); g.bowl(0, m + BAR, w - 5)
        g.bowl(BAR, m, w - 5 - ST, 0, ST); g.bowl(m + BAR, 100 - BAR, w - ST, 0, ST)
    elif ch == "R":
        m = 58
        g.poly([(24, m - 6), (52, m - 6), (w, 100), (w - 27, 100)])
        g.bowl(0, m, w - 3); g.bowl(BAR, m - BAR + 1, w - 3 - ST, 0, ST)
        g.box(0, 0, ST, 100)
    elif ch == "N":
        g.box(0, 0, ST, 100); g.box(w - ST, 0, w, 100)
        g.poly([(0, 0), (26, 0), (w, 100), (w - 26, 100)])
    elif ch == "A":
        g.poly([(w / 2 - 14, 0), (w / 2 + 14, 0), (w, 100), (w - 25, 100), (w / 2, 27), (25, 100), (0, 100)])
        k = 62
        half = lambda y: 12 + (w / 2 - 12 - 12) * y / 100
        g.poly([(w / 2 - half(k), k), (w / 2 + half(k), k), (w / 2 + half(k + 17), k + 17), (w / 2 - half(k + 17), k + 17)])
    elif ch == "I":
        g.box(0, 0, w, 100)
    elif ch in "FE":
        g.box(0, 0, ST, 100); g.box(0, 0, w, BAR); g.box(0, 43, w - 6, 43 + BAR - 1)
        if ch == "E":
            g.box(0, 100 - BAR, w, 100)
    elif ch == "L":
        g.box(0, 0, ST, 100); g.box(0, 100 - BAR, w, 100)
    return g.im


KERN = {("R", "F"): -1, ("F", "I"): 0, ("D", "O"): -3, ("O", "N"): -1, ("A", "I"): -2, ("H", "O"): -2, ("O", "B"): -2, ("B", "D"): 0}


def layout(text, height, track=9):
    """Return [(char, x, w)] and total width in output pixels for a cap height."""
    k = height / 100
    x, out = 0.0, []
    for i, ch in enumerate(text):
        if i:
            x += track + KERN.get((text[i - 1], ch), 0)
        out.append((ch, x * k, WIDTH[ch] * k))
        x += WIDTH[ch]
    return out, x * k


def paste_text(mask, text, x, y, height, track=9):
    """Draw text into a PIL 'L' mask at pixel position (float ok). Returns width."""
    lay, tot = layout(text, height, track)
    for ch, gx, gw in lay:
        if ch not in _cache:
            _cache[ch] = _draw(ch)
        g = _cache[ch].resize((max(1, round(gw)), max(1, round(height))), Image.LANCZOS)
        px, py = round(x + gx), round(y)
        reg = mask.crop((px, py, px + g.width, py + g.height))
        mask.paste(Image.fromarray(np.maximum(np.asarray(reg), np.asarray(g))), (px, py))
    return tot


def track_to_fit(text, height, width):
    base = sum(WIDTH[c] for c in text) + sum(KERN.get(p, 0) for p in zip(text, text[1:]))
    return (width / (height / 100) - base) / (len(text) - 1)
