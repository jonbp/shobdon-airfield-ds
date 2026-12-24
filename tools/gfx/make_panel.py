"""panel.png and the gauge faces. They all share one palette (index 0 = magenta)."""
import math

import numpy as np

from gfxlib import C, Canvas, MAGENTA, bayer, draw_text, rng, save_indexed, snap, text_width
from make_fonts import FONT8, TINY

R_FACE2 = 28.4 ** 2         # face radius 28 (midpoint-circle rounding)
R_BEZEL2 = 31.4 ** 2

# ---------------------------------------------------------------- the shared palette
NAMES = {}
PAL = [MAGENTA]


def reg(name, c):
    NAMES[name] = len(PAL)
    PAL.append(tuple(int(v) for v in snap(c)))
    return NAMES[name]


FACE = reg("face", (16, 16, 24))
WHITE = reg("white", (248, 248, 240))
DIM = reg("dim", (168, 176, 168))
FAINT = reg("faint", (88, 96, 96))
FACE2 = reg("face2", (32, 32, 40))
ORANGE = reg("orange", (248, 136, 32))
RED = reg("red", (216, 56, 40))
CREAM = reg("cream", (248, 232, 184))
CREAM2 = reg("cream2", (200, 184, 136))
BLACK = reg("black", (8, 8, 8))
YELLOW = reg("yellow", (248, 208, 72))
GREENL = reg("greenl", (96, 184, 88))
REDD = reg("redd", (136, 32, 32))
# painted metal ramp (racing green hammer finish)
MET = [reg(f"met{i}", c) for i, c in enumerate([(8, 24, 24), (16, 32, 32), (24, 48, 40), (24, 56, 48), (32, 64, 56), (40, 72, 64),
                                                 (48, 88, 72), (72, 112, 88), (104, 144, 112)])]
# bezel / screw steel ramp
STL = [reg(f"stl{i}", c) for i, c in enumerate([(16, 24, 24), (32, 40, 40), (48, 56, 56), (72, 80, 80), (104, 112, 112),
                                                 (144, 152, 144), (192, 200, 184), (232, 232, 216)])]
# bakelite button ramp
BAK = [reg(f"bak{i}", c) for i, c in enumerate([(16, 24, 32), (32, 40, 48), (40, 56, 64), (56, 72, 80), (80, 96, 104), (120, 136, 136)])]
# slip-ball tube
TUB = [reg(f"tub{i}", c) for i, c in enumerate([(72, 88, 56), (120, 136, 80), (168, 184, 112), (208, 216, 152)])]
LCD = [reg(f"lcd{i}", c) for i, c in enumerate([(8, 24, 24), (16, 32, 32), (16, 40, 40)])]
PAL_ARR = np.array(PAL, float)


# ---------------------------------------------------------------- panel
def ring(a, cx, cy):
    """Bezel: outer radius 31, inner 28, lit from the top left; face plain."""
    y, x = np.mgrid[0:a.shape[0], 0:a.shape[1]]
    dx, dy = x - cx, y - cy
    d2 = dx * dx + dy * dy
    d = np.sqrt(d2)
    lit = (-dx - dy) / np.maximum(d, 1) / math.sqrt(2)          # +1 top-left .. -1 bottom-right
    # contact shadow on the panel just outside the lower right
    sd = np.hypot(x - cx - 1, y - cy - 1.4)
    a[(sd < 32.4) & (d2 > R_BEZEL2)] = MET[1]
    tone = np.clip(np.round(3.2 + 2.7 * lit), 0, 6).astype(int)
    tone_in = np.clip(np.round(2.2 - 2.4 * lit), 0, 5).astype(int)
    steel = np.array(STL)
    m = d2 <= R_BEZEL2
    a[m] = steel[tone][m]
    m = d2 <= 29.4 ** 2                                        # inner lip, shaded the other way
    a[m] = steel[tone_in][m]
    a[d2 <= R_FACE2] = FACE
    for k in (45, 135, 225, 315):                              # bezel fixing screws
        sx, sy = round(cx + 30 * math.cos(math.radians(k))), round(cy + 30 * math.sin(math.radians(k)))
        a[sy, sx] = STL[1]


def screw(a, cx, cy, ang, r=4):
    y, x = np.mgrid[0:a.shape[0], 0:a.shape[1]]
    dx, dy = x - cx, y - cy
    d = np.hypot(dx, dy)
    a[np.hypot(dx - .6, dy - .9) < r + 1.0] = MET[0]
    lit = (-dx - dy) / r / 1.4
    tone = np.clip(np.round(3.6 + 2.2 * lit), 1, 6).astype(int)
    m = d < r + .3
    a[m] = np.array(STL)[tone][m]
    q = math.radians(ang)
    s = np.abs(-dx * math.sin(q) + dy * math.cos(q)) < .62
    a[m & s & (d < r - .3)] = STL[0]


def recess(a, x0, y0, x1, y1, fill):
    """Sunken well with 1px dark lip and a lit lower edge; bounds inclusive."""
    a[y0:y1 + 1, x0:x1 + 1] = MET[0]
    a[y1, x0 + 1:x1 + 1] = MET[6]
    a[y0 + 1:y1 + 1, x1] = MET[6]
    a[y0 + 1:y1, x0 + 1:x1] = fill
    a[y0 + 1, x0 + 1:x1] = BLACK
    a[y0 + 1:y1, x0 + 1] = BLACK


def button(a, x0, y0, x1, y1):
    recess(a, x0, y0, x1, y1, BLACK)
    u0, v0, u1, v1 = x0 + 2, y0 + 2, x1 - 2, y1 - 2
    h = v1 - v0
    for v in range(v0, v1 + 1):
        t = (v - v0) / h
        a[v, u0:u1 + 1] = BAK[3] if t < .42 else BAK[2]
    band = v0 + int(h * .42)
    a[band, u0:u1 + 1:2] = BAK[2]
    a[v0, u0:u1 + 1] = BAK[5]
    a[v0 + 1:v1 + 1, u0] = BAK[4]
    a[v1, u0:u1 + 1] = BAK[1]
    a[v0 + 1:v1 + 1, u1] = BAK[1]
    for cx, cy in ((u0, v0), (u1, v0), (u0, v1), (u1, v1)):
        a[cy, cx] = BLACK


def panel():
    q = rng(12)
    H, W = 192, 256
    y, x = np.mgrid[0:H, 0:W]
    # hammer finish: a slow vertical fall-off with ordered dither and a few flecks
    v = 4.4 - 1.7 * (y / H) + .35 * np.sin(x * .11 + 1.2 * np.sin(y * .09)) * np.sin(y * .13)
    lvl = np.floor(v + bayer(H, W) * .999).astype(int)
    a = np.array(MET)[np.clip(lvl, 1, 5)].astype(np.uint8)
    n = q.random((H, W))
    a[n > .987] = MET[5]; a[n < .013] = MET[1]
    # engraved seam between the gauge block and the control strip
    a[127, :] = MET[0]; a[128, :] = MET[6]
    a[0, :] = MET[7]; a[191, :] = MET[0]
    a[1:191, 0] = MET[6]; a[1:191, 255] = MET[0]
    for r in range(2):
        for c in range(4):
            ring(a, 32 + 64 * c, 32 + 64 * r)
    for i, sx in enumerate((64, 128, 192)):
        screw(a, sx, 64, 25 + 50 * i, 5)
        screw(a, sx, 4, 70 - 40 * i, 3)
        screw(a, sx, 122, 10 + 65 * i, 3)
    for i, (sx, sy) in enumerate(((4, 4), (251, 4), (4, 64), (251, 64), (4, 122), (251, 122))):
        screw(a, sx, sy, 20 + 47 * i, 3)
    # blank keys: source/panel.c letters them, because glider, fixed gear and Spitfire need different ones
    for x0 in (4, 56, 108):
        for y0 in (132, 162):
            button(a, x0, y0, x0 + 47, y0 + 25)
    # readout window
    recess(a, 160, 132, 192, 187, LCD[1])
    a[134:187, 162:192] = LCD[1]
    a[134:136, 162:191] = LCD[0]; a[134:187, 162:163] = LCD[0]
    a[132:188, 192] = MET[6]
    # throttle quadrant
    recess(a, 224, 132, 247, 187, BLACK)
    a[134:187, 226:247] = LCD[0]
    a[132:188, 247] = MET[6]
    a[134:187, 235:238] = BLACK
    a[134:187, 238] = STL[2]
    for i in range(11):                                        # scale marks between legend and slot
        yy = 136 + round(i * 4.8)
        major = i % 5 == 0
        a[yy, (217 if major else 220):223] = CREAM if major else CREAM2
    return a


# ---------------------------------------------------------------- gauge faces
def polar(ang, r):
    t = math.radians(ang)
    return 32 + r * math.sin(t), 32 - r * math.cos(t)


class Face:
    """64x64 index image; lines are drawn supersampled then resolved to white / dim / face."""

    def __init__(self, solid=True):
        self.a = np.zeros((64, 64), np.uint8)
        y, x = np.mgrid[0:64, 0:64]
        self.d2 = (x - 32) ** 2 + (y - 32) ** 2
        self.disc = self.d2 <= R_FACE2
        self.solid = solid
        if solid:
            self.a[self.disc] = FACE

    def ticks(self, angs, r0, r1, width, hi, mid=None, lo=None, thr=(.55, .28)):
        cv = Canvas(65, 65, 10)
        for t in angs:
            p, q = polar(t, r0), polar(t, r1)
            cv.stroke([(p[0] + .5, p[1] + .5), (q[0] + .5, q[1] + .5)], width, (255, 255, 255))
        _, al = cv.down()
        al = al[:64, :64]
        if lo is not None:
            self.a[self.disc & (al > .12)] = lo
        if mid is not None:
            self.a[self.disc & (al > thr[1])] = mid
        self.a[self.disc & (al > thr[0])] = hi

    def num(self, text, ang, r, font=TINY, col=None, dx=0, dy=0):
        px, py = polar(ang, r)
        w = text_width(text, font); h = max(font[c].shape[0] for c in text)
        draw_text(self.a, round(px - (w - 1) / 2 + dx), round(py - (h - 1) / 2 + dy), text, WHITE if col is None else col, font)

    def text(self, text, cy, font=TINY, col=None, cx=32):
        w = text_width(text, font)
        draw_text(self.a, round(cx - (w - 1) / 2), cy, text, DIM if col is None else col, font)

    def hub(self):
        y, x = np.mgrid[0:64, 0:64]
        d = np.hypot(x - 32, y - 32)
        self.a[d < 3.3] = FACE2
        self.a[d < 1.5] = FAINT

    def save(self, name):
        assert not self.a[~self.disc].any()
        save_indexed(self.a, PAL, name)


MAJ = dict(r0=21.6, r1=28.2, width=1.7, hi=WHITE, mid=DIM, lo=FAINT)
MIN = dict(r0=24.6, r1=28.2, width=1.0, hi=DIM, mid=FAINT, thr=(.5, .3))


def asi(top, major, minor, labels, name):
    f = Face()
    ang = lambda v: 320 * v / top
    f.ticks([ang(v) for v in np.arange(0, top + 1, minor) if v % major], **MIN)
    f.ticks([ang(v) for v in np.arange(0, top + 1, major)], **MAJ)
    for v, r, dx, dy in labels:
        f.num(str(v), ang(v), r, dx=dx, dy=dy)
    f.text("KT", 40)
    f.hub()
    f.save(name)


def gauges():
    asi(120, 20, 10, [(0, 17, 0, 0), (20, 16.5, 0, 0), (40, 16.5, 0, 0), (60, 17, 0, 0), (80, 17, 0, 0), (100, 15, 0, 0), (120, 16, 0, 0)], "gauge_asi120.png")
    asi(200, 40, 10, [(0, 17, 0, 0), (40, 16.5, 0, 0), (80, 16.5, 0, 0), (120, 17, 0, 0), (160, 15, 0, 0), (200, 16, 0, 0)], "gauge_asi200.png")
    asi(400, 100, 20, [(0, 17, 0, 0), (100, 15, 0, 0), (200, 17, 0, 0), (300, 15, 0, 0), (400, 16, 0, 0)], "gauge_asi400.png")
    asi(800, 100, 50, [(v, 17, 0, 0) for v in (0, 200, 400, 600)] + [(800, 16, 0, 0)], "gauge_asi800.png")

    f = Face()
    f.ticks([36 * n / 5 for n in range(50) if n % 5], **MIN)
    f.ticks([36 * n for n in range(10)], **dict(MAJ, r0=23.4))
    for n in range(10):
        f.num(str(n), 36 * n, 18.2, FONT8)
    f.text("ALT", 39)
    f.hub()
    f.save("gauge_alt.png")

    f = Face()
    ang = lambda v: 270 + 160 * v / 2000
    f.ticks([ang(v) for v in range(-2000, 2001, 100) if v % 500], **MIN)
    f.ticks([ang(v) for v in range(-2000, 2001, 500)], **dict(MAJ, r0=22.6))
    for v in (0, 500, 1000, 1500, 2000):
        t = str(v // 100)
        for s in ((1, -1) if v else (1,)):
            f.num(t, ang(s * v), 17.6 if v else 18.6, FONT8 if v == 0 else TINY)
    f.text("VSI", 38, cx=33)
    f.hub()
    f.save("gauge_vsi.png")

    f = Face()                                                 # jets: up to 6000 ft/min
    ang = lambda v: 270 + 160 * v / 6
    f.ticks([ang(v / 2) for v in range(-12, 13) if v % 2], **MIN)
    f.ticks([ang(v) for v in range(-6, 7)], **dict(MAJ, r0=22.6))
    for v in (0, 2, 4, 6):
        for s in ((1, -1) if v else (1,)):
            f.num(str(v), ang(s * v), 17.6 if v else 18.6, FONT8)
    f.text("VSI", 38, cx=33)
    f.hub()
    f.save("gauge_vsi6.png")

    f = Face()
    ang = lambda v: -130 + 260 * v / 35
    f.ticks([ang(v) for v in np.arange(0, 35.1, 2.5) if v % 5], **MIN)
    f.ticks([ang(v) for v in range(0, 36, 5)], **MAJ)
    for v in range(0, 36, 5):
        f.num(str(v), ang(v), 16.8)
    f.text("RPM", 42)
    f.text("x100", 49, col=FAINT)
    f.hub()
    f.save("gauge_rpm.png")

    f = Face()                                                 # jets: fan speed in percent
    ang = lambda v: -130 + 260 * v / 110
    f.ticks([ang(v) for v in range(0, 111, 5) if v % 10], **MIN)
    f.ticks([ang(v) for v in range(0, 111, 10)], **MAJ)
    for v in range(0, 101, 20):
        f.num(str(v), ang(v), 16.2 if v == 100 else 16.8)
    f.text("N1", 41)
    f.text("%", 47, FONT8, col=FAINT)
    f.hub()
    f.save("gauge_n1.png")

    f = Face()
    ang = lambda g: -135 + 270 * (g + 4) / 12
    f.ticks([ang(g + .5) for g in range(-4, 8)], **MIN)
    f.ticks([ang(g) for g in range(-4, 9)], **dict(MAJ, r0=23.4))
    for g in range(-4, 9, 2):
        t = ("+" if g > 0 else "") + str(g)
        f.num(str(abs(g)) if g >= 0 else t, ang(g), 18.0, FONT8 if g >= 0 else FONT8)
    f.text("G", 44, FONT8)
    f.hub()
    f.save("gauge_g.png")

    f = Face(solid=False)
    f.ticks([10, 20, -10, -20], 24.4, 28.3, 1.2, WHITE, thr=(.38, 0))
    f.ticks([0, 30, -30, 60, -60], 23, 28.3, 2.0, WHITE, thr=(.42, 0))
    def bar(x0, x1, y0, y1, c):
        f.a[y0:y1 + 1, x0:x1 + 1] = c
    for sgn in (1, -1):                                        # miniature aeroplane, black-edged
        xs = lambda a, b: (32 + a, 32 + b) if sgn > 0 else (32 - b, 32 - a)
        bar(*xs(5, 17), 31, 34, BLACK); bar(*xs(4, 8), 33, 37, BLACK)
        bar(*xs(6, 16), 32, 33, ORANGE); bar(*xs(5, 7), 34, 35, ORANGE); bar(*xs(6, 7), 34, 36, ORANGE)
    bar(30, 34, 30, 34, BLACK); bar(31, 33, 31, 33, ORANGE)
    f.save("gauge_ai.png")

    f = Face(solid=False)
    # lubber mark
    for j in range(6):
        w = 3 - j // 2
        f.a[4 + j, 32 - w:32 + w + 1] = ORANGE
    f.a[4, 28:37] = BLACK
    plan = ["....KK", "...KKW", "...KWK", "KKKKWK", "KWWWWK", "KWKKKK", "KWWWWK", "KKKKWK", "...KWK", "...KWK", ".KKKWK", ".KWWWK", ".KWWWW", ".KKKKK"]
    for j, r in enumerate(plan):
        for i, ch in enumerate(r):
            if ch == ".":
                continue
            c = BLACK if ch == "K" else WHITE
            f.a[26 + j, 27 + i] = c
            f.a[26 + j, 37 - i] = c
    f.save("gauge_di.png")

    f = Face()
    f.ticks([90, 270], 22.4, 28.3, 2.2, WHITE, DIM, FAINT)
    f.ticks([112, 248], 22.4, 28.3, 2.2, WHITE, DIM, FAINT)
    f.num("L", 248, 18.6, FONT8, dx=0, dy=1)
    f.num("R", 112, 18.6, FONT8, dx=0, dy=1)
    f.text("2 MIN", 54, col=DIM)
    # slip tube 30x7 centred on (32, 48): x 17..46, y 45..51
    x0, x1, y0, y1 = 17, 46, 45, 51
    f.a[y0 - 1:y1 + 2, x0 + 1:x1] = FAINT
    f.a[y0 + 1:y1, x0 - 1:x1 + 2] = FAINT
    for j in range(7):
        ins = 2 if j in (0, 6) else (1 if j in (1, 5) else 0)
        f.a[y0 + j, x0 + ins:x1 + 1 - ins] = TUB[[1, 3, 3, 2, 2, 1, 0][j]]
    for xx in (27, 37):
        f.a[y0:y1 + 1, xx] = BLACK
    f.save("gauge_tc.png")


def build():
    save_indexed(panel(), PAL, "panel.png")
    gauges()


if __name__ == "__main__":
    build()
