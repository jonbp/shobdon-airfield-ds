"""Shared helpers for the Shobdon Airfield DS art pipeline (numpy + Pillow only)."""
import math
import os

import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "assets", "gfx")
MAGENTA = (255, 0, 255)
MAX8 = 223  # highest index art may use in 8bpp images

# ---------------------------------------------------------------- identity
# House palette: 1940s-50s airfield poster. Everything is a multiple of 8.
C = dict(
    ink=(16, 24, 32), night=(24, 40, 48),
    green_dk=(16, 48, 40), green=(24, 80, 56), green_mid=(48, 112, 64),
    green_lt=(104, 152, 72), lime=(152, 184, 80),
    cream=(248, 240, 208), sand=(240, 216, 160), straw=(232, 192, 96),
    ochre=(208, 152, 64), earth=(144, 96, 56),
    red=(208, 48, 32), red_dk=(144, 24, 32), orange=(240, 120, 40),
    sky=(120, 184, 208), sky_dk=(56, 128, 168), sky_deep=(32, 88, 136),
    haze=(168, 192, 192), hill=(88, 128, 144),
    white=(248, 248, 248), grey=(136, 144, 144), grey_dk=(72, 80, 88),
)


def path(name):
    return os.path.join(OUT, name)


def snap(a):
    """Quantise to 15-bit colour, expressed as multiples of 8 (max 248)."""
    a = np.asarray(a, dtype=np.float64)
    return (np.clip(np.floor(a / 8.0 + 0.5), 0, 31) * 8).astype(np.uint8)


def mix(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


BAYER4 = (np.array([[0, 8, 2, 10], [12, 4, 14, 6],
                    [3, 11, 1, 9], [15, 7, 13, 5]]) + 0.5) / 16.0
BAYER8 = np.block([[4 * (BAYER4 * 16 - .5), 4 * (BAYER4 * 16 - .5) + 2],
                   [4 * (BAYER4 * 16 - .5) + 3, 4 * (BAYER4 * 16 - .5) + 1]])
BAYER8 = (BAYER8 + 0.5) / 64.0


def bayer(h, w, n=4):
    m = BAYER4 if n == 4 else BAYER8
    return np.tile(m, (h // n + 1, w // n + 1))[:h, :w]


# ---------------------------------------------------------------- vector canvas
class Canvas:
    """Supersampled drawing surface in final-pixel coordinates, straight RGBA."""

    def __init__(self, w, h, ss=8, bg=None):
        self.w, self.h, self.ss = w, h, ss
        self.im = Image.new("RGBA", (w * ss, h * ss), (0, 0, 0, 0) if bg is None else tuple(map(int, bg)) + (255,))
        self.d = ImageDraw.Draw(self.im)

    def _p(self, pts):
        s = self.ss
        return [(x * s, y * s) for x, y in pts]

    @staticmethod
    def _c(c):
        c = tuple(int(round(v)) for v in c)
        return c if len(c) == 4 else c + (255,)

    def poly(self, pts, c):
        self.d.polygon(self._p(pts), fill=self._c(c))

    def rect(self, x0, y0, x1, y1, c):
        s = self.ss
        self.d.rectangle([x0 * s, y0 * s, x1 * s - 1, y1 * s - 1], fill=self._c(c))

    def ellipse(self, cx, cy, rx, ry, c):
        s = self.ss
        self.d.ellipse([(cx - rx) * s, (cy - ry) * s, (cx + rx) * s, (cy + ry) * s], fill=self._c(c))

    def stroke(self, pts, width, c, w2=None, cap="butt"):
        """Thick polyline; width may taper to w2."""
        poly = stroke_poly(pts, width, width if w2 is None else w2)
        self.poly(poly, c)
        if cap == "round":
            self.ellipse(*pts[0], width / 2, width / 2, c)
            e = (width if w2 is None else w2) / 2
            self.ellipse(*pts[-1], e, e, c)

    def masked(self, mask, c):
        """Fill a full-res boolean / 0..255 mask with a colour or RGB array."""
        if mask.dtype == bool:
            mask = mask.astype(np.uint8) * 255
        m = Image.fromarray(mask.astype(np.uint8), "L")
        if isinstance(c, np.ndarray):
            src = Image.fromarray(np.dstack([c.astype(np.uint8), np.full(c.shape[:2], 255, np.uint8)]), "RGBA")
        else:
            src = Image.new("RGBA", self.im.size, self._c(c))
        self.im.paste(src, (0, 0), m)
        self.d = ImageDraw.Draw(self.im)

    def shape_mask(self, fn):
        """Run fn(canvas) on a blank twin, return its coverage at full res."""
        t = Canvas(self.w, self.h, self.ss)
        fn(t)
        return np.asarray(t.im)[..., 3] > 127

    def grid(self):
        """Full-res coordinate arrays in final pixels."""
        s = self.ss
        y, x = np.mgrid[0:self.h * s, 0:self.w * s]
        return (x + .5) / s, (y + .5) / s

    def down(self):
        """Box-filter to final size -> (rgb float, alpha float 0..1)."""
        a = np.asarray(self.im, dtype=np.float64)
        s = self.ss
        a = a.reshape(self.h, s, self.w, s, 4)
        al = a[..., 3:] / 255.0
        rgb = (a[..., :3] * al).sum((1, 3))
        cov = al.sum((1, 3))
        rgb = np.where(cov > 0, rgb / np.maximum(cov, 1e-9), 0)
        return rgb, cov[..., 0] / (s * s)


def stroke_poly(pts, w0, w1):
    pts = np.asarray(pts, float)
    d = np.gradient(pts, axis=0) if len(pts) > 2 else np.repeat((pts[1] - pts[0])[None], len(pts), 0)
    n = np.stack([-d[:, 1], d[:, 0]], 1)
    n /= np.maximum(np.hypot(n[:, 0], n[:, 1]), 1e-9)[:, None]
    seg = np.r_[0, np.cumsum(np.hypot(*np.diff(pts, axis=0).T))]
    w = (w0 + (w1 - w0) * seg / max(seg[-1], 1e-9))[:, None] / 2
    return [tuple(p) for p in np.vstack([pts + n * w, (pts - n * w)[::-1]])]


def bez(p0, p1, p2, p3=None, n=32):
    t = np.linspace(0, 1, n)[:, None]
    p0, p1, p2 = map(np.asarray, (p0, p1, p2))
    if p3 is None:
        r = (1 - t) ** 2 * p0 + 2 * t * (1 - t) * p1 + t ** 2 * p2
    else:
        r = (1 - t) ** 3 * p0 + 3 * t * (1 - t) ** 2 * p1 + 3 * t ** 2 * (1 - t) * p2 + t ** 3 * np.asarray(p3)
    return [tuple(p) for p in r]


def smooth(pts, n=12):
    """Catmull-Rom through points."""
    p = np.asarray(pts, float)
    p = np.vstack([2 * p[0] - p[1], p, 2 * p[-1] - p[-2]])
    out = []
    for i in range(1, len(p) - 2):
        t = np.linspace(0, 1, n, endpoint=False)[:, None]
        a, b, c, d = p[i - 1:i + 3]
        out.append(.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3))
    out.append(p[-2][None])
    return [tuple(q) for q in np.vstack(out)]


def mirror(pts, w=256):
    return [(w - x, y) for x, y in pts]


# ---------------------------------------------------------------- indexed output
def save_indexed(idx, palette, name):
    idx = np.asarray(idx, dtype=np.uint8)
    im = Image.fromarray(idx, "P")
    pal = [tuple(int(v) for v in c) for c in palette]
    pal += [(0, 0, 0)] * (256 - len(pal))
    im.putpalette([v for c in pal for v in c])
    im.save(path(name), optimize=False)
    return im


def reduce_colours(cols, weights, n):
    """Weighted k-means in a green-weighted space, then snapped to 15-bit."""
    W = np.array([1.0, 1.35, .8])
    X = cols.astype(float) * W
    order = np.argsort(-weights)
    centres = [X[order[0]]]
    dist = ((X - centres[0]) ** 2).sum(1)
    for _ in range(1, n):  # farthest-first seeding weighted by popularity
        i = int(np.argmax(dist * np.sqrt(weights)))
        centres.append(X[i])
        dist = np.minimum(dist, ((X - X[i]) ** 2).sum(1))
    K = np.array(centres)
    for _ in range(12):
        lab = ((X[:, None] - K[None]) ** 2).sum(2).argmin(1)
        for k in range(n):
            m = lab == k
            if m.any():
                K[k] = np.average(X[m], axis=0, weights=weights[m])
    return np.unique(snap(K / W), axis=0)


def index_image(rgb, name, mask=None, n=None, fixed=()):
    """Snap an RGB image to 15-bit, reduce, and save as P.

    mask: boolean opacity (False -> index 0 magenta). n: max total entries.
    Opaque images leave index 0 black and unused, because the DS treats it as clear on backgrounds.
    """
    n = n or MAX8 + 1
    q = snap(rgb)
    has_t = mask is not None
    op = np.ones(q.shape[:2], bool) if mask is None else mask
    cols, inv, cnt = np.unique(q[op].reshape(-1, 3), axis=0, return_inverse=True, return_counts=True)
    room = n - 1
    if len(cols) > room:
        pal = reduce_colours(cols, cnt.astype(float), room - len(fixed))
        if len(fixed):
            pal = np.unique(np.vstack([pal, np.array(fixed, np.uint8)]), axis=0)
        W = np.array([1.0, 1.35, .8])
        near = (((cols[:, None].astype(float) - pal[None]) * W) ** 2).sum(2).argmin(1)
    else:
        pal, near = cols, np.arange(len(cols))
    idx = np.zeros(q.shape[:2], np.uint8)
    idx[op] = near[inv.ravel()] + 1
    palette = [MAGENTA if has_t else (0, 0, 0)] + [tuple(c) for c in pal]
    save_indexed(idx, palette, name)
    return idx, palette


# ---------------------------------------------------------------- hand-drawn sprites
def parse_glyph(spec):
    rows = []
    for tok in spec.split():
        r, _, k = tok.partition("x")
        rows += [r] * (int(k) if k else 1)
    w = max(len(r) for r in rows) if rows else 0
    return np.array([[ch == "1" for ch in r.ljust(w, "0")] for r in rows], bool).reshape(len(rows), w)


def draw_text(idx, x, y, text, col, font, gap=1, space=3):
    """Proportional text into an index array; returns the x after the text."""
    for ch in text:
        if ch == " ":
            x += space
            continue
        g = font[ch]
        h, w = g.shape
        for j, i in zip(*np.nonzero(g)):
            if 0 <= y + j < idx.shape[0] and 0 <= x + i < idx.shape[1]:
                idx[y + j, x + i] = col
        x += w + gap
    return x - gap


def text_width(text, font, gap=1, space=3):
    return sum(space if c == " " else font[c].shape[1] + gap for c in text) - gap


def rng(seed):
    return np.random.default_rng(seed)
