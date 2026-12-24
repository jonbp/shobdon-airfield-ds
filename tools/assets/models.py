"""Procedural low-poly aircraft -> DS display lists.

Model space: x = right, y = up, z = back (so the nose points to -z), metres.
Vertices are v16 with 1.0 = 4 m.  Each face carries its own colour (DIF_AMB) and normal.
"""
import math
import struct

import numpy as np

UNIT = 1024          # v16 per metre (4096 / 4)


def c15(r, g, b):
    return (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10


class Mesh:
    def __init__(self):
        self.faces = []

    def face(self, pts, col, two=False, out=None):
        p = [np.array(q, float) for q in pts]
        if out is not None:                      # flip so that the normal agrees with `out`
            n = np.cross(p[1] - p[0], p[2] - p[0])
            if np.linalg.norm(n) < 1e-7 and len(p) == 4:
                n = np.cross(p[2] - p[0], p[3] - p[0])
            if np.dot(n, out) < 0:
                p = p[::-1]
        n = np.cross(p[1] - p[0], p[2] - p[0])
        if len(p) == 4 and np.linalg.norm(n) < 1e-7:
            n = np.cross(p[2] - p[0], p[3] - p[0])
        ln = np.linalg.norm(n)
        if ln < 1e-7:
            return
        self.faces.append((p, n / ln, c15(*col)))
        if two:
            self.faces.append((p[::-1], -n / ln, c15(*col)))

    def mirror_x(self, start):
        for p, n, c in self.faces[start:]:
            q = [np.array((-v[0], v[1], v[2])) for v in p][::-1]
            self.faces.append((q, np.array((-n[0], n[1], n[2])), c))

    def loft(self, sections, cols, n=8, cap=True, squareness=0.0):
        """sections: (z, cx, cy, half-width, half-height_top, half-height_bottom); cols(seg, k) -> colour"""
        rings = []
        for z, cx, cy, w, ht, hb in sections:
            r = []
            for k in range(n):
                a = 2 * math.pi * (k + 0.5) / n
                s, c = math.sin(a), math.cos(a)
                q = 1 + squareness * (abs(s * c) * 2) * 0.35
                r.append((cx + w * s * q, cy + (ht if c > 0 else hb) * c * q, z))
            rings.append(r)
        for i in range(len(rings) - 1):
            for k in range(n):
                k2 = (k + 1) % n
                col = cols(i, k)
                if col is None:
                    continue
                a = 2 * math.pi * (k + 1) / n
                self.face([rings[i][k], rings[i + 1][k], rings[i + 1][k2], rings[i][k2]], col, out=(math.sin(a), math.cos(a), 0))
        if cap:
            for ring, rev, i in ((rings[0], False, 0), (rings[-1], True, len(rings) - 2)):
                w = max(abs(a[0] - b[0]) for a in ring for b in ring)
                if w < 0.06:
                    continue
                r = ring[::-1] if rev else ring
                c = cols(i, 0) or (60, 60, 60)
                for q in range(1, n - 1, 2):
                    self.face([r[0], r[q], r[q + 1], r[(q + 2) % n]] if q + 2 < n else [r[0], r[q], r[q + 1]], c,
                              out=(0, 0, 1 if rev else -1))

    def wing(self, root, tip, th, top, bot, edge=None, tipcol=None, split=None):
        """root/tip: (x, y, z_le, chord).  Diamond section: 2 top, 2 bottom faces."""
        def sec(s, t):
            x, y, z, c = s
            return [(x, y, z), (x, y + t * c, z + c * 0.3), (x, y, z + c), (x, y - t * c * 0.45, z + c * 0.35)]
        secs = [root] + ([split] if split else []) + [tip]
        for i in range(len(secs) - 1):
            a, b = sec(secs[i], th), sec(secs[i + 1], th)
            cT, cB = (top, bot) if not (tipcol and i == len(secs) - 2) else (tipcol, tipcol)
            self.face([a[0], b[0], b[1], a[1]], edge or cT, out=(0, 1, 0))
            self.face([a[1], b[1], b[2], a[2]], cT, out=(0, 1, 0))
            self.face([a[0], a[3], b[3], b[0]], cB, out=(0, -1, 0))
            self.face([a[3], a[2], b[2], b[3]], cB, out=(0, -1, 0))
        b = sec(tip, th)
        self.face([b[0], b[3], b[2], b[1]], tipcol or top, out=(1, 0, 0))

    def fin(self, pts, col, t=0.05):
        """Vertical surface: polygon in the y-z plane drawn from both sides."""
        self.face([(t, y, z) for y, z in pts], col, out=(1, 0, 0))
        self.face([(-t, y, z) for y, z in pts], col, out=(-1, 0, 0))

    def strut(self, a, b, w, col):
        a, b = np.array(a, float), np.array(b, float)
        d = b - a
        s = np.cross(d, (0, 0, 1.0))
        if np.linalg.norm(s) < 1e-3:
            s = np.cross(d, (0, 1.0, 0))
        s = s / np.linalg.norm(s) * w / 2
        f = np.cross(d, s)
        f = f / np.linalg.norm(f) * w / 2
        self.face([a - s, b - s, b + s, a + s], col, True)
        self.face([a - f, b - f, b + f, a + f], col, True)

    def wheel(self, x, y, z, r, w, col=(40, 40, 44)):
        n = 6
        pts = [(y + r * math.sin(2 * math.pi * k / n), z + r * math.cos(2 * math.pi * k / n)) for k in range(n)]
        for k in range(n):
            a, b = pts[k], pts[(k + 1) % n]
            self.face([(x - w, *a), (x + w, *a), (x + w, *b), (x - w, *b)], col, out=(0, (a[0] + b[0]) / 2 - y, (a[1] + b[1]) / 2 - z))
        for sx in (1, -1):
            q = pts if sx < 0 else pts[::-1]
            self.face([(x + sx * w, *q[k]) for k in (0, 1, 2, 3)], (120, 120, 124), out=(sx, 0, 0))
            self.face([(x + sx * w, *q[k]) for k in (3, 4, 5, 0)], (120, 120, 124), out=(sx, 0, 0))


GLASS = (88, 136, 168)


def high_wing(body, trim, wingc, span, chord, length, strut=True, taper=0.75, wingy=0.72, wheel_y=-1.15, nose_z=-1.95):
    m = Mesh()
    L = length
    tailz = nose_z + L

    def col(i, k):
        if i == 0:
            return trim
        if i in (2, 3) and k in (0, 7, 1, 6):
            return GLASS
        if k in (2, 5) and i < 5:
            return trim if i > 0 else body
        return body
    m.loft([(nose_z, 0, -0.05, 0.16, 0.16, 0.16), (nose_z + 0.25, 0, -0.08, 0.46, 0.34, 0.42), (-0.85, 0, -0.05, 0.54, 0.42, 0.55),
            (-0.25, 0, 0.05, 0.56, 0.62, 0.62), (1.05, 0, 0.05, 0.52, 0.60, 0.58), (2.2, 0, 0.05, 0.30, 0.34, 0.34),
            (tailz - 0.25, 0, 0.10, 0.07, 0.14, 0.12)], col, 8, squareness=0.5)
    s = len(m.faces)
    hb = span / 2
    m.wing((0.0, wingy, -0.55, chord), (hb, wingy + 0.14, -0.55 + chord * (1 - taper) * 0.35, chord * taper), 0.10, wingc, (216, 216, 208),
           split=(hb * 0.86, wingy + 0.12, -0.55 + chord * (1 - taper) * 0.28, chord * (taper + 0.05)), tipcol=trim)
    m.wing((0.03, 0.18, tailz - 1.0, 0.85), (1.55, 0.18, tailz - 0.85, 0.62), 0.06, wingc, body)
    if strut:
        m.strut((0.50, -0.42, -0.10), (hb * 0.52, wingy + 0.04, 0.0), 0.09, body)
    m.strut((0.35, -0.45, 0.35), (1.12, wheel_y + 0.22, 0.42), 0.10, body)
    m.wheel(1.15, wheel_y + 0.20, 0.42, 0.21, 0.07)
    m.mirror_x(s)
    m.strut((0, -0.40, nose_z + 0.55), (0, wheel_y + 0.18, nose_z + 0.62), 0.08, (150, 150, 150))
    m.wheel(0, wheel_y + 0.17, nose_z + 0.62, 0.18, 0.06)
    # the coloured cap sits on top of the lower part, not over it: two skins in one plane flicker
    m.fin([(0.18, tailz - 1.25), (0.85, tailz - 0.771), (0.85, tailz), (0.10, tailz)], body)
    m.fin([(0.85, tailz - 0.771), (1.30, tailz - 0.45), (1.30, tailz), (0.85, tailz)], trim)
    return m


def low_wing(body, trim, wingc, span, chord, length, nose_z, tail_gear, canopy, radial=False, tips=None, spat=False):
    m = Mesh()
    tailz = nose_z + length

    def col(i, k):
        if i == 0:
            return trim
        if k in (2, 5) and i >= 1:
            return trim if not tail_gear else body
        return body
    m.loft([(nose_z, 0, 0.0, 0.14, 0.14, 0.14), (nose_z + 0.22, 0, 0.0, 0.42, 0.34, 0.40), (-0.75, 0, 0.02, 0.50, 0.42, 0.52),
            (0.9, 0, 0.05, 0.50, 0.46, 0.50), (2.2, 0, 0.12, 0.32, 0.32, 0.34), (tailz - 0.2, 0, 0.22, 0.06, 0.12, 0.10)], col, 8, squareness=0.4)
    z0, z1, h = canopy
    m.loft([(z0, 0, 0.32, 0.30, 0.10, 0.02), (z0 + 0.45, 0, 0.36, 0.42, 0.50 * h, 0.02), (z1 - 0.5, 0, 0.36, 0.40, 0.46 * h, 0.02),
            (z1, 0, 0.36, 0.22, 0.08, 0.02)], lambda i, k: GLASS if k in (0, 1, 6, 7) else None, 8, cap=False)
    s = len(m.faces)
    hb = span / 2
    m.wing((0.35, -0.34, -0.55, chord), (hb, -0.34 + hb * 0.09, -0.35, chord * 0.62), 0.10, wingc, body,
           split=(hb * 0.84, -0.34 + hb * 0.076, -0.38, chord * 0.68), tipcol=tips or trim)
    m.wing((0.03, 0.30, tailz - 0.95, 0.80), (1.60, 0.30, tailz - 0.80, 0.55), 0.06, wingc, body)
    if tail_gear:
        m.strut((1.20, -0.35, -0.55), (1.35, -1.05, -0.62), 0.12, body)
        m.wheel(1.36, -1.12, -0.62, 0.23, 0.08)
    else:
        m.strut((1.45, -0.30, 0.42), (1.50, -0.85, 0.45), 0.11, body)
        m.wheel(1.50, -0.90, 0.45, 0.21, 0.07 if not spat else 0.11, (40, 40, 44) if not spat else body)
    m.mirror_x(s)
    if tail_gear:
        m.wheel(0, -0.35, tailz - 0.55, 0.11, 0.04)
    else:
        m.strut((0, -0.35, nose_z + 0.5), (0, -0.92, nose_z + 0.62), 0.08, (150, 150, 150))
        m.wheel(0, -0.92, nose_z + 0.62, 0.18, 0.06)
    m.fin([(0.28, tailz - 1.15), (1.35, tailz - 0.50), (1.35, tailz - 0.05), (0.05, tailz + 0.05)], body if not tail_gear else trim)
    return m


def c42():
    m = high_wing((240, 240, 240), (32, 104, 176), (248, 248, 248), 9.45, 1.35, 6.2, wheel_y=-1.25, nose_z=-1.75)
    return m


def c152():
    return high_wing((248, 248, 248), (200, 40, 32), (248, 248, 248), 10.2, 1.55, 7.3)


def pa28():
    return low_wing((248, 248, 240), (32, 72, 144), (248, 248, 248), 10.7, 1.75, 7.2, -2.25, False, (-0.95, 1.55, 1.05), spat=True)


def chipmunk():
    m = low_wing((232, 232, 232), (208, 32, 32), (232, 232, 232), 10.47, 1.70, 7.75, -2.35, True, (-0.75, 1.75, 1.10), tips=(208, 32, 32))
    return m


def ask21():
    m = Mesh()
    W, R = (248, 248, 248), (208, 40, 32)
    m.loft([(-3.1, 0, -0.08, 0.05, 0.05, 0.05), (-2.6, 0, -0.06, 0.24, 0.20, 0.24), (-1.6, 0, 0.0, 0.34, 0.34, 0.40), (-0.2, 0, 0.0, 0.35, 0.40, 0.44),
            (0.9, 0, 0.06, 0.24, 0.28, 0.30), (2.2, 0, 0.10, 0.12, 0.13, 0.13), (4.95, 0, 0.18, 0.05, 0.08, 0.08)],
           lambda i, k: R if i == 0 else GLASS if i in (1, 2) and k in (0, 1, 6, 7) else W, 8)
    s = len(m.faces)
    m.wing((0.0, 0.22, -0.30, 1.15), (8.5, 0.72, 0.05, 0.42), 0.09, W, (232, 232, 232), split=(6.9, 0.56, -0.05, 0.66), tipcol=R)
    m.wing((0.03, 1.42, 4.35, 0.62), (1.55, 1.42, 4.45, 0.40), 0.05, W, W, tipcol=R)
    m.mirror_x(s)
    m.fin([(0.22, 4.05), (1.45, 4.40), (1.45, 5.05), (0.10, 5.15)], W)
    m.wheel(0, -0.56, 0.12, 0.22, 0.07)
    m.wheel(0, -0.52, -1.30, 0.14, 0.05)
    return m


def pitts():
    m = Mesh()
    R, W = (216, 32, 32), (248, 248, 248)
    m.loft([(-1.85, 0, 0, 0.14, 0.14, 0.14), (-1.65, 0, 0, 0.46, 0.42, 0.44), (-0.9, 0, 0, 0.48, 0.44, 0.50), (0.3, 0, 0.02, 0.42, 0.42, 0.46),
            (1.2, 0, 0.06, 0.32, 0.42, 0.36), (2.75, 0, 0.16, 0.05, 0.12, 0.10)],
           lambda i, k: (W if (k + i) % 4 == 0 and i > 1 else R), 8, squareness=0.4)
    m.loft([(0.10, 0, 0.38, 0.18, 0.06, 0.02), (0.45, 0, 0.40, 0.26, 0.36, 0.02), (0.95, 0, 0.40, 0.18, 0.26, 0.02), (1.25, 0, 0.40, 0.06, 0.06, 0.02)],
           lambda i, k: GLASS if k in (0, 1, 6, 7) else None, 8, cap=False)
    s = len(m.faces)
    m.wing((0.0, 0.92, -1.05, 0.92), (2.64, 0.92, -0.62, 0.86), 0.08, R, W, split=(1.5, 0.92, -0.82, 0.90), tipcol=W)
    m.wing((0.35, -0.38, -0.42, 0.90), (2.50, -0.28, -0.40, 0.84), 0.08, R, W, split=(1.4, -0.33, -0.41, 0.88), tipcol=W)
    m.strut((1.95, -0.30, 0.0), (1.98, 0.92, -0.35), 0.10, W)
    m.strut((0.38, 0.35, -0.75), (0.55, 0.90, -0.60), 0.06, W)
    m.strut((0.35, -0.40, -0.75), (0.80, -0.98, -0.52), 0.10, R)
    m.wheel(0.82, -0.96, -0.50, 0.19, 0.09, R)
    m.wing((0.03, 0.22, 2.10, 0.62), (1.10, 0.22, 2.25, 0.45), 0.05, R, W)
    m.mirror_x(s)
    m.fin([(0.22, 1.95), (1.02, 2.40), (1.02, 2.85), (0.05, 2.95)], R)
    m.wheel(0, -0.24, 2.80, 0.09, 0.03)
    return m


def spitfire(gear):
    m = Mesh()
    G, B, S, SKY = (88, 104, 72), (112, 120, 128), (152, 168, 176), (200, 208, 176)     # dark green, ocean grey, medium sea grey, sky
    m.loft([(-4.35, 0, 0.02, 0.06, 0.06, 0.06), (-3.75, 0, 0.0, 0.40, 0.38, 0.40), (-2.2, 0, 0.0, 0.46, 0.46, 0.60), (-0.3, 0, 0.0, 0.48, 0.48, 0.66),
            (1.4, 0, 0.04, 0.42, 0.52, 0.56), (3.2, 0, 0.12, 0.24, 0.32, 0.34), (5.2, 0, 0.22, 0.07, 0.13, 0.12)],
           lambda i, k: SKY if i == 0 else S if k in (3, 4) else (G if (i + (k > 3)) % 2 else B), 8)
    m.loft([(-0.55, 0, 0.42, 0.20, 0.08, 0.02), (-0.10, 0, 0.44, 0.30, 0.44, 0.02), (0.65, 0, 0.44, 0.28, 0.42, 0.02), (1.7, 0, 0.44, 0.16, 0.12, 0.02)],
           lambda i, k: (GLASS if i < 2 else G) if k in (0, 1, 6, 7) else None, 8, cap=False)
    s = len(m.faces)
    # elliptical wing: three tapering panels
    sec = [(0.30, -0.42, -1.35, 2.55), (2.6, -0.22, -1.22, 2.30), (4.3, -0.02, -0.90, 1.62), (5.5, 0.10, -0.40, 0.60)]
    for i in range(3):
        m.wing(sec[i], sec[i + 1], 0.055, (G, B, G)[i], S)
    # roundels
    m.face([(3.35, 0.03, -0.75), (3.35, 0.03, 0.15), (4.15, 0.10, 0.15), (4.15, 0.10, -0.75)], (40, 56, 120), out=(0, 1, 0))
    m.face([(3.6, 0.07, -0.47), (3.6, 0.07, -0.13), (3.9, 0.10, -0.13), (3.9, 0.10, -0.47)], (184, 48, 40), out=(0, 1, 0))
    m.wing((0.04, 0.32, 4.15, 0.95), (1.60, 0.32, 4.45, 0.55), 0.05, G, S)
    if gear:
        m.strut((1.0, -0.40, -0.85), (0.90, -1.35, -0.78), 0.14, S)
        m.wheel(0.90, -1.45, -0.78, 0.30, 0.09)
    m.mirror_x(s)
    m.fin([(0.30, 3.75), (1.35, 4.45), (1.45, 4.85), (1.10, 5.35), (0.05, 5.30)][:4], G)
    m.fin([(0.30, 3.75), (1.10, 5.35), (0.05, 5.30)], G, 0.05)
    # tail band + flash
    m.fin([(0.62, 4.15), (0.98, 4.40), (0.98, 4.65), (0.62, 4.65)], (184, 48, 40), 0.09)
    m.wheel(0, -0.22, 4.7, 0.13, 0.05)
    return m


def parked(col):
    """Very cheap static aircraft for the apron (about 24 faces)."""
    m = Mesh()
    W = (240, 240, 240)
    m.loft([(-1.9, 0, 0, 0.3, 0.3, 0.3), (-0.6, 0, 0, 0.5, 0.5, 0.5), (0.9, 0, 0.1, 0.45, 0.5, 0.5), (5.2, 0, 0.15, 0.06, 0.12, 0.1)],
           lambda i, k: GLASS if i == 1 and k in (0, 3) else (col if k in (1, 2) else W), 4)
    m.face([(-5, 0.75, -0.5), (-5, 0.75, 0.9), (5, 0.75, 0.9), (5, 0.75, -0.5)], W, True)
    m.face([(-1.6, 0.2, 4.4), (-1.6, 0.2, 5.2), (1.6, 0.2, 5.2), (1.6, 0.2, 4.4)], W, True)
    m.fin([(0.2, 4.0), (1.3, 4.7), (1.3, 5.2), (0.1, 5.2)], col)
    for x in (-1.1, 1.1):
        m.strut((x * 0.5, -0.3, 0.4), (x, -1.1, 0.4), 0.18, (70, 70, 74))
    m.strut((0, -0.3, -1.3), (0, -1.1, -1.3), 0.16, (70, 70, 74))
    return m


def cross(m, at, u, v, r, out):
    """Black cross with a white edge, on the plane through `at` spanned by u and v; r = half its size in metres."""
    at, u, v, out = (np.array(q, float) for q in (at, u, v, out))
    for k, (w, col) in enumerate(((0.44, (240, 240, 240)), (0.22, (24, 24, 28)))):
        c, e = at + out * 0.03 * k, r * (1 if k == 0 else 0.98)
        for a, b in ((u, v), (v, u)):
            m.face([c + a * e + b * r * w, c - a * e + b * r * w, c - a * e - b * r * w, c + a * e - b * r * w], col, out=out)


def bf109():
    m = Mesh()
    G, G2, S, BLUE, Y = (72, 88, 64), (96, 108, 84), (128, 144, 144), (152, 176, 192), (224, 184, 48)    # greens, mottled side, pale blue, yellow nose
    m.loft([(-3.15, 0, 0.0, 0.06, 0.06, 0.06), (-2.55, 0, 0.0, 0.36, 0.36, 0.38), (-1.15, 0, 0.0, 0.44, 0.44, 0.56), (0.5, 0, 0.02, 0.42, 0.50, 0.54),
            (2.5, 0, 0.10, 0.26, 0.34, 0.34), (5.0, 0, 0.22, 0.06, 0.15, 0.13)],
           lambda i, k: (40, 48, 44) if i == 0 else Y if i == 1 else BLUE if k in (3, 4) else S if k in (2, 5) else G, 8)
    m.loft([(-0.35, 0, 0.42, 0.24, 0.10, 0.02), (-0.05, 0, 0.44, 0.28, 0.44, 0.02), (0.75, 0, 0.44, 0.26, 0.40, 0.02), (1.35, 0, 0.44, 0.16, 0.10, 0.02)],
           lambda i, k: (GLASS if i < 2 else G2) if k in (0, 1, 6, 7) else None, 8, cap=False)
    s = len(m.faces)
    m.wing((0.30, -0.36, -1.30, 2.15), (4.93, 0.14, -0.72, 1.05), 0.055, G, BLUE, split=(2.6, -0.11, -1.0, 1.62))
    m.wing((0.04, 0.56, 4.05, 0.95), (1.55, 0.60, 4.25, 0.60), 0.05, G, BLUE)
    m.strut((0.10, 0.12, 4.45), (0.95, 0.55, 4.45), 0.07, BLUE)
    cross(m, (3.70, 0.12, -0.22), (1, 0.108, 0), (0, 0, 1), 0.52, (0, 1, 0))
    cross(m, (3.70, -0.07, -0.22), (1, 0.108, 0), (0, 0, 1), 0.52, (0, -1, 0))
    cross(m, (0.36, 0.06, 2.0), (-0.07, 0, 1), (0, 1, 0), 0.30, (1, 0, 0))
    m.mirror_x(s)
    m.fin([(0.30, 3.70), (1.25, 4.35), (1.30, 4.95), (0.05, 5.15)], G)
    m.fin([(0.62, 4.62), (1.18, 4.62), (1.18, 5.02), (0.62, 5.08)], Y, 0.07)
    return m


def he111():
    m = Mesh()
    G, G2, S, BLUE = (68, 80, 60), (52, 66, 56), (96, 108, 92), (152, 176, 192)
    m.loft([(-7.1, 0, -0.10, 0.15, 0.15, 0.15), (-6.5, 0, -0.05, 0.62, 0.60, 0.62), (-5.0, 0, 0.0, 0.80, 0.84, 0.86), (-1.0, 0, 0.0, 0.85, 1.00, 0.95),
            (3.2, 0, 0.12, 0.66, 0.82, 0.70), (7.2, 0, 0.30, 0.30, 0.46, 0.38), (9.2, 0, 0.38, 0.07, 0.16, 0.14)],
           lambda i, k: GLASS if i < 2 else BLUE if k in (3, 4) else S if k in (2, 5) else (G2 if i % 2 else G), 8)
    m.loft([(0.2, 0, 0.85, 0.30, 0.10, 0.02), (0.8, 0, 0.88, 0.34, 0.42, 0.02), (1.8, 0, 0.84, 0.20, 0.08, 0.02)],
           lambda i, k: GLASS if k in (0, 1, 6, 7) else None, 8, cap=False)                            # dorsal gunner
    s = len(m.faces)
    sec = [(0.6, -0.55, -2.7, 4.7), (3.6, -0.30, -2.5, 4.1), (8.0, 0.28, -1.6, 2.9), (11.3, 0.74, -0.4, 1.1)]
    for i in range(3):
        m.wing(sec[i], sec[i + 1], 0.06, (G, G2, G)[i], BLUE)
    e = Mesh()
    e.loft([(-5.3, 2.75, -0.35, 0.10, 0.10, 0.10), (-4.8, 2.75, -0.35, 0.44, 0.44, 0.48), (-2.6, 2.75, -0.35, 0.50, 0.50, 0.70), (-0.4, 2.75, -0.35, 0.36, 0.34, 0.40)],
           lambda i, k: (40, 48, 44) if i == 0 else BLUE if k in (2, 3) else G2, 6)
    m.faces += e.faces
    m.wing((0.05, 0.42, 6.3, 2.0), (3.9, 0.50, 7.1, 0.8), 0.05, G, BLUE, split=(2.4, 0.47, 6.7, 1.6))
    cross(m, (8.6, 0.52, -0.55), (1, 0.13, 0), (0, 0, 1), 0.85, (0, 1, 0))
    cross(m, (8.6, 0.20, -0.55), (1, 0.13, 0), (0, 0, 1), 0.85, (0, -1, 0))
    cross(m, (0.64, 0.15, 4.1), (-0.09, 0, 1), (0, 1, 0), 0.52, (1, 0, 0))
    m.mirror_x(s)
    m.fin([(0.55, 6.5), (2.35, 7.7), (2.45, 8.6), (0.30, 9.4)], G)
    return m


def dakota():
    m = Mesh()
    G, G2, S, GREY = (92, 96, 60), (80, 86, 56), (104, 108, 76), (144, 152, 160)           # olive drab over neutral grey
    m.loft([(-9.7, 0, -0.30, 0.15, 0.15, 0.15), (-9.1, 0, -0.20, 0.72, 0.66, 0.70), (-7.7, 0, -0.05, 1.12, 0.95, 1.05), (-6.5, 0, 0.05, 1.25, 1.55, 1.20), (2.2, 0, 0.10, 1.25, 1.35, 1.20),
            (6.2, 0, 0.35, 0.80, 0.95, 0.78), (9.8, 0, 0.72, 0.10, 0.25, 0.18)],
           lambda i, k: GLASS if i == 2 and k in (0, 1, 6, 7) else GREY if k in (3, 4) else S if k in (2, 5) else (G2 if i % 2 else G), 8)
    s = len(m.faces)
    sec = [(1.0, -0.85, -3.6, 4.5), (4.4, -0.75, -3.4, 4.2), (10.0, -0.05, -1.95, 2.9), (14.2, 0.48, -0.7, 1.3)]
    for i in range(3):
        m.wing(sec[i], sec[i + 1], 0.055, (G, G2, G)[i], GREY)
    e = Mesh()
    e.loft([(-5.9, 2.75, -0.65, 0.12, 0.12, 0.12), (-5.5, 2.75, -0.65, 0.62, 0.62, 0.62), (-3.4, 2.75, -0.65, 0.66, 0.62, 0.72), (-0.2, 2.75, -0.70, 0.30, 0.25, 0.35)],
           lambda i, k: (40, 44, 40) if i == 0 else GREY if k in (2, 3) else G2, 6)
    m.faces += e.faces
    y = lambda x: -0.75 + (x - 4.4) * 0.125
    for k in range(5):                                      # black and white stripes, as in 1944
        a, b, c = 5.2 + k * 0.62, 5.2 + (k + 1) * 0.62, (240, 240, 240) if k % 2 == 0 else (28, 28, 30)
        za, zb = -3.4 + (a - 4.4) * 0.26, -3.4 + (b - 4.4) * 0.26
        for d in (1, -1):
            t = 0.25 if d > 0 else -0.14
            m.face([(a, y(a) + t, za + 1.1), (b, y(b) + t, zb + 1.1), (b, y(b) + t * 0.55, zb + 3.1), (a, y(a) + t * 0.55, za + 3.1)], c, out=(0, d, 0))
    m.face([(9.0, 0.02, -1.35), (9.0, 0.02, -0.05), (10.3, 0.20, -0.05), (10.3, 0.20, -1.35)], (40, 56, 120), out=(0, 1, 0))
    m.face([(9.4, 0.10, -0.95), (9.4, 0.10, -0.45), (9.9, 0.17, -0.45), (9.9, 0.17, -0.95)], (184, 48, 40), out=(0, 1, 0))
    m.wing((0.05, 0.72, 6.6, 2.4), (4.0, 0.80, 7.6, 1.0), 0.05, G, GREY)
    m.mirror_x(s)
    m.fin([(1.0, 5.4), (3.3, 8.0), (3.4, 9.0), (0.5, 10.1)], G)
    m.fin([(1.6, 8.0), (2.2, 8.0), (2.2, 8.6), (1.6, 8.6)], (184, 48, 40), 0.08)
    return m


SUIT, SUIT2, BOOT, VEST, SKIN, HELMET, PACK = (92, 96, 104), (72, 78, 88), (44, 36, 30), (232, 184, 40), (224, 176, 144), (84, 56, 36), (176, 168, 136)


def limb(m, a, b, ra, rb, col):
    """A tapered three-sided tube from a to b."""
    a, b = np.array(a, float), np.array(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    u = np.cross(d, (0.3, 0.2, 0.93)); u /= np.linalg.norm(u)
    v = np.cross(d, u)
    p = [u * math.cos(k * 2 * math.pi / 3) + v * math.sin(k * 2 * math.pi / 3) for k in range(3)]
    for k in range(3):
        q = (k + 1) % 3
        m.face([a + p[k] * ra, b + p[k] * rb, b + p[q] * rb, a + p[q] * ra], col, out=p[k] + p[q])


def airman(hanging):
    """1.8 m tall; the origin is at the shoulders, where the harness holds him.  Tumbling with arms and legs out, or hanging from the lines."""
    m = Mesh()
    # body, narrow end down
    m.loft([(-0.13, 0, -0.27, 0.13, 0.26, 0.30), (0.0, 0, -0.27, 0.22, 0.34, 0.36), (0.13, 0, -0.27, 0.16, 0.30, 0.30)], lambda i, k: VEST if i == 0 and k in (0, 1, 6, 7) else SUIT if i == 0 else PACK if k in (2, 3, 4, 5) else SUIT2, 8)
    m.loft([(-0.12, 0, 0.20, 0.06, 0.08, 0.09), (-0.02, 0, 0.20, 0.12, 0.14, 0.14), (0.11, 0, 0.21, 0.08, 0.09, 0.09)], lambda i, k: SKIN if i == 0 and k in (2, 3, 4, 5) else HELMET, 8)
    s = len(m.faces)
    if hanging:
        limb(m, (0.20, -0.06, 0), (0.30, 0.22, -0.12), 0.075, 0.06, SUIT)
        limb(m, (0.30, 0.22, -0.12), (0.22, 0.52, -0.02), 0.06, 0.045, SUIT2)
        limb(m, (0.11, -0.58, 0), (0.13, -0.98, -0.16), 0.10, 0.075, SUIT)
        limb(m, (0.13, -0.98, -0.16), (0.12, -1.40, 0.02), 0.075, 0.055, SUIT2)
        limb(m, (0.12, -1.38, 0.05), (0.12, -1.48, -0.18), 0.06, 0.05, BOOT)
    else:
        limb(m, (0.19, -0.06, 0), (0.50, 0.06, -0.08), 0.075, 0.06, SUIT)
        limb(m, (0.50, 0.06, -0.08), (0.66, 0.32, -0.20), 0.06, 0.045, SUIT2)
        limb(m, (0.11, -0.58, 0), (0.34, -0.90, -0.12), 0.10, 0.075, SUIT)
        limb(m, (0.34, -0.90, -0.12), (0.46, -1.24, 0.10), 0.075, 0.055, SUIT2)
        limb(m, (0.45, -1.22, 0.10), (0.52, -1.36, -0.08), 0.06, 0.05, BOOT)
    m.mirror_x(s)
    return m


def canopy():
    """An open parachute, 7.4 m across, over its harness at the origin.  Seen from inside too, where it is in shade."""
    m, n = Mesh(), 12
    ring = [(3.70, 5.60), (3.45, 6.75), (2.20, 7.85), (0.35, 8.35)]
    pt = lambda r, y, k: (r * math.sin(2 * math.pi * k / n), y, r * math.cos(2 * math.pi * k / n))
    for k in range(n):
        a = 2 * math.pi * (k + 0.5) / n
        c, d = ((208, 204, 192), (136, 134, 130)) if k & 1 else ((168, 158, 134), (112, 106, 96))
        for i in range(3):
            (r0, y0), (r1, y1) = ring[i], ring[i + 1]
            q = [pt(r0, y0, k), pt(r0, y0, k + 1), pt(r1, y1, k + 1), pt(r1, y1, k)]
            up = (r0 - r1) * 1.0 / (y1 - y0 + 0.01)
            m.face(q, c, out=(math.sin(a), up, math.cos(a)))
            m.face(q[::-1], d, out=(-math.sin(a), -up, -math.cos(a)))
        if not k & 1:                                       # the lines gather at two points above the shoulders
            x, y, z = pt(3.70, 5.60, k)
            s = 0.25 if x >= 0 else -0.25
            t = np.cross((x - s, y - 0.5, z), (0, 1, 0)); t = t / np.linalg.norm(t) * 0.035
            m.face([(s, 0.45, 0), (x + t[0], y, z + t[2]), (x - t[0], y, z - t[2])], (212, 208, 196), True)
    return m


# ---------------------------------------------------------------- landmarks: metres, x = east, z = south, y = 0 the ground; drawn at four times the scale
def box(m, x0, x1, y0, y1, z0, z1, col, top=None):
    for q, o in (([(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)], (0, 0, 1)), ([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)], (0, 0, -1)),
                 ([(x0, y0, z0), (x0, y0, z1), (x0, y1, z1), (x0, y1, z0)], (-1, 0, 0)), ([(x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (x1, y1, z0)], (1, 0, 0))):
        m.face(q, col, out=o)
    if top:
        m.face([(x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1)], top, out=(0, 1, 0))


def gable(m, x0, x1, z0, z1, y, rise, col, roof, along="x"):
    """A pitched roof on a box; `along` is the direction of the ridge."""
    if along == "x":
        c = (z0 + z1) / 2
        m.face([(x0, y, z0), (x1, y, z0), (x1, y + rise, c), (x0, y + rise, c)], roof, out=(0, 1, -1))
        m.face([(x0, y, z1), (x1, y, z1), (x1, y + rise, c), (x0, y + rise, c)], roof, out=(0, 1, 1))
        for x, o in ((x0, -1), (x1, 1)):
            m.face([(x, y, z0), (x, y, z1), (x, y + rise, c)], col, out=(o, 0, 0))
    else:
        c = (x0 + x1) / 2
        m.face([(x0, y, z0), (x0, y, z1), (c, y + rise, z1), (c, y + rise, z0)], roof, out=(-1, 1, 0))
        m.face([(x1, y, z0), (x1, y, z1), (c, y + rise, z1), (c, y + rise, z0)], roof, out=(1, 1, 0))
        for z, o in ((z0, -1), (z1, 1)):
            m.face([(x0, y, z), (x1, y, z), (c, y + rise, z)], col, out=(0, 0, o))


def drum(m, x, z, r, y0, y1, col, top, n=8, r1=None, peak=None):
    """A round tower; `peak` gives it a pointed roof."""
    r1 = r if r1 is None else r1
    p = lambda q, y, k: (x + q * math.sin(2 * math.pi * (k + 0.5) / n), y, z + q * math.cos(2 * math.pi * (k + 0.5) / n))
    for k in range(n):
        a = 2 * math.pi * (k + 1) / n
        m.face([p(r, y0, k), p(r, y0, k + 1), p(r1, y1, k + 1), p(r1, y1, k)], col, out=(math.sin(a), 0.01, math.cos(a)))
        if peak:
            m.face([p(r1, y1, k), p(r1, y1, k + 1), (x, peak, z)], top, out=(math.sin(a), 0.6, math.cos(a)))
    if not peak:
        for q in range(1, n - 1, 2):
            m.face([p(r1, y1, 0), p(r1, y1, q), p(r1, y1, q + 1)] + ([p(r1, y1, q + 2)] if q + 2 < n else []), top, out=(0, 1, 0))


def curtain(m, pts, h, t, col, top, base=-6, close=True):
    """A wall along the points, t thick, h high."""
    for i in range(len(pts) if close else len(pts) - 1):
        (ax, az), (bx, bz) = pts[i], pts[(i + 1) % len(pts)]
        l = math.hypot(bx - ax, bz - az); nx, nz = (bz - az) / l * t / 2, -(bx - ax) / l * t / 2
        for s in (1, -1):
            m.face([(ax + nx * s, base, az + nz * s), (bx + nx * s, base, bz + nz * s), (bx + nx * s, h, bz + nz * s), (ax + nx * s, h, az + nz * s)], col, out=(nx * s, 0, nz * s))
        m.face([(ax + nx, h, az + nz), (bx + nx, h, bz + nz), (bx - nx, h, bz - nz), (ax - nx, h, az - nz)], top, out=(0, 1, 0))


STONE, STONE2, PALE, SLATE, LEAD, LAWN = (176, 164, 140), (152, 140, 120), (208, 200, 180), (96, 100, 112), (128, 136, 144), (112, 160, 72)


def croft():
    m = Mesh()
    box(m, -16, 16, -6, 11, -14, 14, PALE)
    gable(m, -16, 16, -14, 0, 11, 4, PALE, SLATE); gable(m, -16, 16, 0, 14, 11, 4, PALE, SLATE)
    for x in (-16, 16):
        for z in (-14, 14):
            drum(m, x, z, 3.6, -6, 14, STONE, LEAD, 8)
    box(m, -3, 3, -1, 13, 13.5, 16.5, STONE, LEAD)
    box(m, 34, 41, -4, 6, -4, 14, STONE); gable(m, 34, 41, -4, 14, 6, 4, STONE, SLATE, "z")            # the little church in front
    drum(m, 37.5, -6, 2.4, -4, 10, STONE2, SLATE, 6, peak=13)
    return m


def wigmore():
    m = Mesh()
    drum(m, 0, 0, 46, -10, 5, (96, 136, 64), (112, 152, 72), 10, r1=26)                               # the mound
    curtain(m, [(-24, 10), (-14, 24), (8, 25), (24, 12)], 9, 2.4, STONE2, STONE, 0, False)
    curtain(m, [(20, -16), (2, -25), (-16, -20)], 11, 2.4, STONE, STONE2, 0, False)
    drum(m, 24, 12, 5, 0, 14, STONE, STONE2, 8); drum(m, -24, 8, 5, 0, 10, STONE2, STONE, 8)
    box(m, -20, -11, 0, 16, -22, -14, STONE, STONE2)
    curtain(m, [(-34, 40), (-6, 52), (30, 46)], 4, 2, STONE2, STONE, -8, False)                        # what is left of the outer wall
    return m


def berrington():
    m = Mesh()
    RED, IVORY = (184, 128, 104), (224, 208, 184)
    box(m, -16, 16, -5, 13, -12, 12, RED)
    for q, o in (([(-16, 13, -12), (16, 13, -12), (9, 17, -3), (-9, 17, -3)], (0, 1, -1)), ([(-16, 13, 12), (16, 13, 12), (9, 17, 3), (-9, 17, 3)], (0, 1, 1)),
                 ([(-16, 13, -12), (-16, 13, 12), (-9, 17, 3), (-9, 17, -3)], (-1, 1, 0)), ([(16, 13, -12), (16, 13, 12), (9, 17, 3), (9, 17, -3)], (1, 1, 0))):
        m.face(q, SLATE, out=o)
    m.face([(-9, 17, -3), (9, 17, -3), (9, 17, 3), (-9, 17, 3)], LEAD, out=(0, 1, 0))
    for x in (-7, -2.6, 2.6, 7):                                                                     # portico
        box(m, x - 0.7, x + 0.7, -1, 10.5, 15, 16.4, IVORY)
    box(m, -8.6, 8.6, 10.5, 12.5, 11.5, 17, IVORY); gable(m, -8.6, 8.6, 11.5, 17, 12.5, 3, IVORY, SLATE, "z")
    for x0, x1, z0, z1 in ((-26, -17, -40, -26), (17, 26, -40, -26), (-8, 8, -46, -38)):                # pavilions round the courtyard
        box(m, x0, x1, -4, 8, z0, z1, RED); gable(m, x0, x1, z0, z1, 8, 3, RED, SLATE, "x")
    return m


def ludlow():
    m = Mesh()
    outer = [(-52, -30), (-20, -62), (34, -58), (78, -30), (82, 40), (30, 62), (-30, 58), (-50, 20)]
    curtain(m, outer, 9, 2.6, STONE2, STONE)
    for i in (1, 3, 4, 5, 6):
        drum(m, *outer[i], 4.5, -8, 12, STONE, STONE2, 6)
    inner = [(-48, -24), (-20, -54), (10, -42), (14, -8), (-8, 16), (-42, 12)]
    curtain(m, inner, 13, 3, STONE, PALE)
    drum(m, -48, -24, 6, -10, 18, STONE2, STONE, 8)
    box(m, -14, 2, -8, 24, 2, 16, STONE, STONE2)                                                      # the great tower
    for x in (-14, 0):
        for z in (2, 14):
            box(m, x, x + 2, 24, 27, z, z + 2, STONE2, STONE)
    drum(m, -10, -16, 5, 0, 11, PALE, STONE2, 8)                                                      # round chapel
    box(m, -34, -4, -4, 13, -52, -40, STONE2, (120, 112, 96))                                          # great hall, open to the sky
    box(m, -34, -26, 13, 20, -52, -40, STONE, STONE2)
    return m


def stokesay():
    m = Mesh()
    TIMBER, YELLOW = (96, 72, 52), (224, 184, 104)
    box(m, -6, 5, -4, 9, -14, 14, PALE); gable(m, -6, 5, -14, 14, 9, 7, PALE, (128, 116, 100), "z")     # hall
    for z in (-7, 0, 7):                                                                             # cross gables over the windows
        m.face([(5.1, 4, z - 2), (5.1, 4, z + 2), (5.1, 12, z)], (72, 80, 96), out=(1, 0, 0))
        m.face([(-6.1, 4, z - 2), (-6.1, 4, z + 2), (-6.1, 12, z)], (72, 80, 96), out=(-1, 0, 0))
    drum(m, 0, 21, 7, -4, 20, STONE, STONE2, 8); drum(m, 5.5, 18, 2.4, -4, 23, STONE2, STONE, 6)          # south tower
    drum(m, -2, -19, 6, -4, 9, STONE, STONE, 6); drum(m, -2, -19, 7.4, 9, 13, YELLOW, (128, 116, 100), 6, peak=18)      # north tower with its timber top
    curtain(m, [(6, 28), (32, 26), (36, -16), (4, -24)], 3, 1.6, STONE2, STONE, -4, False)
    box(m, 30, 39, -3, 7, 0, 10, YELLOW); gable(m, 30, 39, 0, 10, 7, 5, YELLOW, (128, 116, 100), "z")    # gatehouse
    for z in (1.6, 5, 8.4):
        m.face([(39.1, 0, z - 0.4), (39.1, 0, z + 0.4), (39.1, 7, z + 0.4), (39.1, 7, z - 0.4)], TIMBER, out=(1, 0, 0))
        m.face([(29.9, 0, z - 0.4), (29.9, 0, z + 0.4), (29.9, 7, z + 0.4), (29.9, 7, z - 0.4)], TIMBER, out=(-1, 0, 0))
    return m


def domes():
    m = Mesh()
    W, G = (240, 240, 244), (168, 172, 172)
    for x, z, r, h in ((0, 0, 9, 13), (30, 12, 6, 15)):
        drum(m, x, z, r * 0.62, -8, h - r * 0.75, G, G, 8)
        ring = [(math.sin(a) * r, h + -math.cos(a) * r) for a in (0.7, 1.2, 1.7, 2.2, 2.7)]
        for i in range(4):
            (r0, y0), (r1, y1) = ring[i], ring[i + 1]
            p = lambda q, y, k: (x + q * math.sin(2 * math.pi * k / 10), y, z + q * math.cos(2 * math.pi * k / 10))
            for k in range(10):
                a = 2 * math.pi * (k + 0.5) / 10
                m.face([p(r0, y0, k), p(r0, y0, k + 1), p(r1, y1, k + 1), p(r1, y1, k)], W, out=(math.sin(a), (y0 + y1) / 2 / r - h / r, math.cos(a)))
        for q in range(1, 9, 2):
            t = [(x + ring[4][0] * math.sin(2 * math.pi * k / 10), ring[4][1], z + ring[4][0] * math.cos(2 * math.pi * k / 10)) for k in (0, q, q + 1, q + 2)]
            m.face(t, W, out=(0, 1, 0))
    box(m, 10, 24, -6, 6, -10, -1, G, (120, 124, 124))
    return m


def cathedral(L, W, tower, stone, west):
    """Nave and choir along x, the west end at -x, a tower over the crossing."""
    m = Mesh()
    w, ai = W * 0.29, W * 0.5
    dark = tuple(int(c * 0.86) for c in stone)
    box(m, -L * 0.5, L * 0.5, -5, 11, -ai, ai, dark)                                                  # aisles
    m.face([(-L * 0.5, 11, -ai), (L * 0.5, 11, -ai), (L * 0.5, 14, -w), (-L * 0.5, 14, -w)], LEAD, out=(0, 1, -0.4))
    m.face([(-L * 0.5, 11, ai), (L * 0.5, 11, ai), (L * 0.5, 14, w), (-L * 0.5, 14, w)], LEAD, out=(0, 1, 0.4))
    box(m, -L * 0.5, L * 0.5, 11, 21, -w, w, stone); gable(m, -L * 0.5, L * 0.5, -w, w, 21, 7, stone, SLATE)
    T = W * 0.95
    box(m, -w, w, -5, 20, -T, T, stone); gable(m, -w, w, -T, T, 20, 7, stone, SLATE, "z")               # transepts
    box(m, L * 0.5, L * 0.5 + 14, -5, 9, -w * 0.9, w * 0.9, dark); gable(m, L * 0.5, L * 0.5 + 14, -w * 0.9, w * 0.9, 9, 5, dark, SLATE)       # lady chapel
    t = w * 0.98
    box(m, -t, t, 18, tower - 6, -t, t, stone, LEAD)
    for x, z, o in ((0, t + 0.15, (0, 0, 1)), (0, -t - 0.15, (0, 0, -1)), (t + 0.15, 0, (1, 0, 0)), (-t - 0.15, 0, (-1, 0, 0))):                # bell openings
        for d in (-0.42, 0.42):
            c = d * t
            q = [(c - 1.1, 30, z), (c + 1.1, 30, z), (c + 1.1, tower - 11, z), (c - 1.1, tower - 11, z)] if o[0] == 0 else [(x, 30, c - 1.1), (x, 30, c + 1.1), (x, tower - 11, c + 1.1), (x, tower - 11, c - 1.1)]
            m.face(q, (72, 68, 72), out=o)
    for x in (-t, t):
        for z in (-t, t):
            drum(m, x, z, 1.5, tower - 9, tower - 4, stone, stone, 4, peak=tower + 1)
    for k in range(-5, 6):                                                                           # tall windows between the buttresses
        x = k * L / 12
        if abs(x) < w + 2:
            continue
        for z, o in ((ai + 0.12, 1), (-ai - 0.12, -1)):
            m.face([(x - 1.2, 2, z), (x + 1.2, 2, z), (x + 1.2, 9, z), (x - 1.2, 9, z)], (72, 76, 92), out=(0, 0, o))
    if west:
        m.face([(-L * 0.5 - 0.15, 6, -3.4), (-L * 0.5 - 0.15, 6, 3.4), (-L * 0.5 - 0.15, 20, 3.4), (-L * 0.5 - 0.15, 20, -3.4)], (72, 76, 92), out=(-1, 0, 0))
    lawn = [(-L * 0.62, 0.4, -W * 1.25), (L * 0.66, 0.4, -W * 1.25), (L * 0.66, 0.4, W * 1.25), (-L * 0.62, 0.4, W * 1.25)]
    m.face(lawn, LAWN, out=(0, 1, 0))
    return m


def dam():
    """Water spilling down the face, which looks towards +x."""
    m = Mesh()
    ROCK, W1, W2 = (112, 108, 104), (232, 240, 248), (200, 212, 224)
    top, foot, half = 16, -14, 90                             # the ground at its middle is part of the way down the valley
    for k in range(18):
        a, b = -half + k * 2 * half / 18, -half + (k + 1) * 2 * half / 18
        edge = k in (0, 1, 16, 17)
        fa, fb = (max(-1.0, 1 - 2.2 * max(0, abs(t) / half - 0.42)) for t in (a, b))                      # the valley sides rise towards the ends
        ya, yb = (top + (foot - top) * max(0.12, f) for f in (fa, fb))
        m.face([(3, top, a), (3, top, b), (3 + (top - yb) * 0.55, yb, b), (3 + (top - ya) * 0.55, ya, a)], ROCK if edge else W1 if k % 2 else W2, out=(1, 0.5, 0))
    m.face([(-3, top, -half), (-3, top, half), (3, top, half), (3, top, -half)], (168, 164, 156), out=(0, 1, 0))
    m.face([(-3, top, -half), (-3, top, half), (-3, 0, half), (-3, 0, -half)], ROCK, out=(-1, 0, 0))
    for z in (-half + 6, half - 6):
        box(m, -5, 5, top - 3, top + 7, z - 4, z + 4, (152, 148, 140), SLATE)
    for z in (-30, 22):                                                                              # turbine houses
        box(m, 34, 46, -14, 6, z, z + 14, (160, 152, 140)); gable(m, 34, 46, z, z + 14, 6, 4, (160, 152, 140), SLATE, "z")
    m.face([(-3, top - 2, -66), (-3, top - 2, 66), (-100, top - 2, 58), (-100, top - 2, -30)], (56, 96, 152), out=(0, 1, 0))         # the lake, up to the wall
    return m


def shrink(m, k=0.25):
    m.faces = [([v * k for v in p], n, c) for p, n, c in m.faces]
    return m


def pack(cmds):
    """[(cmd, [params])] -> packed GXFIFO display list preceded by its length in words."""
    out = []
    for i in range(0, len(cmds), 4):
        g = cmds[i:i + 4]
        g = g + [(0, [])] * (4 - len(g))
        out.append(g[0][0] | g[1][0] << 8 | g[2][0] << 16 | g[3][0] << 24)
        for _, p in g:
            out += [v & 0xFFFFFFFF for v in p]
    return struct.pack(f"<{len(out) + 1}I", len(out), *out)


def display_list(m, ambient=5):
    cmds = []
    quads = [f for f in m.faces if len(f[0]) == 4]
    tris = [f for f in m.faces if len(f[0]) == 3]
    last = None
    for kind, faces in ((1, quads), (0, tris)):
        if not faces:
            continue
        cmds.append((0x40, [kind]))
        for p, n, c in faces:
            assert max(abs(t) for v in p for t in v) < 31.99, "too big for v16"
            if c != last:                         # diffuse = colour, ambient = a share of it, in eighths
                a = sum(((c >> s & 31) * ambient >> 3) << s for s in (0, 5, 10))
                cmds.append((0x30, [c | a << 16]))
                last = c
            q = [max(-512, min(511, round(v * 511))) & 1023 for v in n]
            cmds.append((0x21, [q[0] | q[1] << 10 | q[2] << 20]))
            for v in p:
                x, y, z = (int(round(t * UNIT)) & 0xFFFF for t in v)
                cmds.append((0x23, [x | y << 16, z]))
    cmds.append((0x41, []))
    return pack(cmds), len(m.faces)


# ---------------------------------------------------------------- jets
RING = (25, 62, 81, 118, 155)                    # degrees from the top; the narrow band between 62 and 81 is the window line
TOP, UPPER, BAND, SIDE, LOWER, BOTTOM = range(6)
TYRE, STEEL, DARK, METAL = (40, 40, 44), (150, 152, 156), (36, 38, 44), (176, 180, 184)


def tube(m, secs, cols, ring=RING, nose=None, tail=None):
    """Fuselage of ten sides: secs (z, cy, half-width, height above and below cy); cols(segment, band) -> colour."""
    ang = [math.radians(a) for a in ring]
    ang += [2 * math.pi - a for a in ang[::-1]]
    n = len(ang)
    band = [UPPER, BAND, SIDE, LOWER, BOTTOM, LOWER, SIDE, BAND, UPPER, TOP]
    rings = [[(w * math.sin(a), cy + (ht if math.cos(a) > 0 else hb) * math.cos(a), z) for a in ang] for z, cy, w, ht, hb in secs]
    for i in range(len(secs) - 1):
        for k in range(n):
            k2 = (k + 1) % n
            mid = ang[k] + ((ang[k2] - ang[k]) % (2 * math.pi)) / 2
            m.face([rings[i][k], rings[i + 1][k], rings[i + 1][k2], rings[i][k2]], cols(i, band[k]), out=(math.sin(mid), math.cos(mid), 0))
    for r, col, z in ((rings[0], nose, -1), (rings[-1], tail, 1)):
        if col:
            for q in range(1, n - 1, 2):
                m.face([r[0], r[q], r[q + 1], r[q + 2]] if q + 2 < n else [r[0], r[q], r[q + 1]], col, out=(0, 0, z))


def nacelle(m, x, y, z0, z1, r, col, lip, pylon=None):
    """Engine pod: bright lip, dark intake and exhaust.  pylon: (y, z) corners of its side view."""
    n = 6
    def ring(z, q):
        return [(x + q * math.sin(math.pi * (2 * k + 1) / n), y + q * math.cos(math.pi * (2 * k + 1) / n), z) for k in range(n)]
    L = z1 - z0
    rs = [ring(z0, r * 0.90), ring(z0 + L * 0.16, r), ring(z0 + L * 0.62, r * 0.97), ring(z1, r * 0.60)]
    for i, c in enumerate((lip, col, STEEL)):
        for k in range(n):
            k2 = (k + 1) % n
            a = math.pi * (2 * k + 2) / n
            m.face([rs[i][k], rs[i + 1][k], rs[i + 1][k2], rs[i][k2]], c, out=(math.sin(a), math.cos(a), 0))
    for q, z in ((rs[0], -1), (rs[3], 1)):
        m.face([q[0], q[1], q[2], q[3]], DARK, out=(0, 0, z))
        m.face([q[3], q[4], q[5], q[0]], DARK, out=(0, 0, z))
    if pylon:
        for e in (1, -1):
            m.face([(x + e * 0.12, a, b) for a, b in pylon], METAL, out=(e, 0, 0))


def leg(m, x, y, z, ground, r, w, lean=0.0):
    """Undercarriage leg with one (wide) wheel."""
    m.strut((x - lean, y, z), (x, ground + r, z), max(0.12, r * 0.42), STEEL)
    m.wheel(x, ground + r, z, r, w, TYRE)


def citation(gear):
    m = Mesh()
    W, NAVY, GOLD, BELLY = (248, 248, 248), (28, 48, 96), (208, 160, 64), (200, 204, 212)
    tube(m, [(-7.4, -0.15, 0.08, 0.08, 0.08), (-6.5, -0.10, 0.44, 0.34, 0.40), (-5.2, 0.0, 0.72, 0.62, 0.72), (-4.0, 0.05, 0.80, 0.92, 0.82), (1.4, 0.05, 0.80, 0.90, 0.82),
             (4.6, 0.22, 0.56, 0.64, 0.56), (7.6, 0.52, 0.14, 0.20, 0.18)],
         lambda i, b: GLASS if i == 2 and b in (TOP, UPPER) else DARK if b == BAND and i == 3 else NAVY if b == SIDE and i < 5 else GOLD if b == BAND else BELLY if b in (LOWER, BOTTOM) else W,
         tail=DARK)
    s = len(m.faces)
    m.wing((0.0, -0.62, -1.35, 3.05), (7.75, -0.28, 0.35, 1.15), 0.07, W, BELLY, edge=METAL, split=(7.0, -0.31, 0.19, 1.33), tipcol=NAVY)
    m.wing((0.0, 3.15, 6.75, 1.55), (3.1, 3.15, 7.65, 0.80), 0.05, W, BELLY, edge=METAL)
    nacelle(m, 1.36, 0.62, 1.7, 4.9, 0.50, W, METAL)
    m.wing((0.55, 0.52, 2.5, 1.7), (1.0, 0.55, 2.5, 1.6), 0.06, W, W)
    if gear:
        leg(m, 2.0, -0.55, 0.55, -1.55, 0.29, 0.11)
    m.mirror_x(s)
    if gear:
        leg(m, 0, -0.6, -5.3, -1.55, 0.22, 0.09)
    m.fin([(0.75, 3.9), (3.15, 6.7), (3.15, 8.1), (0.60, 7.4)], NAVY, 0.09)
    return m


def bae146(gear):
    m = Mesh()
    W, RED, GREEN, BELLY = (248, 248, 244), (200, 40, 40), (32, 112, 72), (196, 202, 208)
    tube(m, [(-13.2, -0.35, 0.15, 0.15, 0.15), (-12.2, -0.30, 0.90, 0.75, 0.88), (-10.8, -0.08, 1.52, 1.25, 1.55), (-9.4, 0.0, 1.78, 1.78, 1.80), (6.0, 0.0, 1.78, 1.78, 1.80),
             (10.8, 0.62, 1.05, 1.12, 1.05), (15.0, 1.10, 0.30, 0.45, 0.40)],
         lambda i, b: GLASS if i == 2 and b in (TOP, UPPER) else DARK if b == BAND and i == 3 else GREEN if b == SIDE else BELLY if b in (LOWER, BOTTOM) else W, nose=W, tail=STEEL)
    s = len(m.faces)
    m.wing((0.0, 1.95, -2.9, 4.8), (13.15, 1.15, 0.65, 1.65), 0.075, W, BELLY, edge=METAL, split=(12.2, 1.21, 0.39, 1.88), tipcol=RED)
    m.wing((0.0, 5.75, 12.7, 2.6), (5.5, 5.75, 14.2, 1.25), 0.05, W, BELLY, edge=METAL)
    for x, y, z in ((4.3, 0.62, -3.6), (7.4, 0.45, -2.75)):
        nacelle(m, x, y, z, z + 3.0, 0.68, W, RED, [(y + 0.5, z + 0.8), (y + 1.25, z + 1.9), (y + 1.1, z + 4.0), (y + 0.4, z + 2.9)])
    if gear:
        leg(m, 2.35, -1.2, 0.65, -2.75, 0.48, 0.32, lean=0.9)
    m.mirror_x(s)
    if gear:
        leg(m, 0, -1.4, -10.1, -2.75, 0.38, 0.24)
    m.fin([(1.55, 9.0), (5.75, 12.5), (5.75, 15.0), (1.45, 14.6)], RED, 0.16)
    return m


def a320(gear):
    m = Mesh()
    W, BLUE, SKY, BELLY = (248, 248, 248), (24, 64, 136), (56, 144, 200), (200, 206, 214)
    tube(m, [(-16.4, -0.40, 0.18, 0.18, 0.18), (-15.3, -0.34, 1.02, 0.86, 1.00), (-13.8, -0.08, 1.66, 1.42, 1.68), (-12.2, 0.0, 1.98, 2.00, 2.05), (7.5, 0.0, 1.98, 2.00, 2.05),
             (14.2, 0.75, 1.22, 1.30, 1.22), (20.9, 1.55, 0.28, 0.42, 0.36)],
         lambda i, b: GLASS if i == 2 and b in (TOP, UPPER) else DARK if b == BAND and i == 3 else BLUE if i == 5 and b != BOTTOM else SKY if i == 4 and b in (SIDE, LOWER) else BELLY if b in (LOWER, BOTTOM) else W, nose=W, tail=STEEL)
    s = len(m.faces)
    m.wing((0.0, -1.35, -5.7, 7.8), (17.0, 0.35, 3.3, 1.55), 0.07, (228, 232, 236), BELLY, edge=METAL, split=(6.4, -0.75, -2.3, 4.2))
    m.face([(17.0, 0.35, 3.5), (17.0, 0.35, 4.85), (17.45, 2.2, 5.7), (17.45, 2.2, 5.0)], BLUE, True)
    m.wing((0.30, 0.95, 15.3, 3.7), (6.2, 1.50, 18.7, 1.45), 0.05, W, BELLY, edge=METAL)
    nacelle(m, 5.75, -2.05, -5.9, -1.5, 1.12, BLUE, METAL, [(-1.1, -4.6), (-0.85, -2.6), (-0.95, 0.2), (-1.7, -1.7)])
    if gear:
        leg(m, 3.8, -0.9, 1.1, -3.45, 0.58, 0.40)
    m.mirror_x(s)
    if gear:
        leg(m, 0, -1.6, -11.0, -3.45, 0.40, 0.28)
    m.fin([(1.95, 12.6), (8.2, 18.5), (8.2, 20.5), (1.75, 20.0)], BLUE, 0.20)
    return m


def jumbo(gear):
    """Drawn at half size: 70 m do not fit into a display list."""
    m = Mesh()
    W, RED, BELLY, WING = (248, 248, 248), (192, 32, 40), (192, 198, 206), (212, 216, 222)
    tube(m, [(-30.5, -0.95, 0.35, 0.35, 0.35), (-28.5, -0.70, 1.80, 1.55, 1.75), (-25.8, -0.25, 2.80, 2.85, 2.75), (-22.6, 0.0, 3.25, 4.45, 3.30), (-9.5, 0.0, 3.25, 4.45, 3.30),
             (-4.5, 0.0, 3.25, 3.30, 3.30), (18.0, 0.0, 3.25, 3.25, 3.30), (29.0, 1.35, 1.85, 2.00, 1.90), (39.8, 2.80, 0.42, 0.65, 0.60)],
         lambda i, b: GLASS if i == 2 and b in (TOP, UPPER) else DARK if b == BAND and 2 < i < 6 else RED if b == SIDE and i > 0 else BELLY if b in (LOWER, BOTTOM) else W, nose=W, tail=STEEL)
    s = len(m.faces)
    m.wing((0.0, -1.95, -13.5, 17.0), (32.2, 1.60, 11.2, 4.0), 0.065, WING, BELLY, edge=METAL, split=(12.0, -0.85, -4.3, 9.6))
    m.face([(32.2, 1.6, 11.8), (32.2, 1.6, 15.0), (32.8, 3.5, 16.6), (32.8, 3.5, 15.2)], RED, True)
    m.wing((0.40, 1.70, 27.5, 8.4), (11.0, 2.80, 36.8, 2.7), 0.05, WING, BELLY, edge=METAL)
    for x, y, z in ((11.7, -3.15, -9.4), (20.8, -2.15, -2.6)):
        nacelle(m, x, y, z, z + 6.4, 1.42, WING, METAL, [(y + 1.2, z + 1.8), (y + 1.9, z + 4.6), (y + 1.7, z + 8.6), (y + 0.7, z + 6.0)])
    if gear:
        leg(m, 5.5, -1.6, 1.0, -5.6, 0.62, 0.62)
        m.wheel(5.5, -4.98, 2.5, 0.62, 0.62, TYRE)
        leg(m, 1.9, -2.9, 4.3, -5.6, 0.62, 0.62)
    m.mirror_x(s)
    if gear:
        leg(m, 0, -2.9, -22.5, -5.6, 0.62, 0.42)
    m.fin([(3.1, 21.5), (13.8, 32.6), (13.8, 36.8), (3.0, 37.4)], RED, 0.30)
    m.scale = 2
    return shrink(m, 0.5)


def typhoon(gear):
    m = Mesh()
    G, G2, PALE, RADOME = (132, 142, 152), (112, 122, 132), (156, 166, 174), (96, 104, 112)
    tube(m, [(-8.3, -0.08, 0.03, 0.03, 0.03), (-6.9, 0.0, 0.33, 0.31, 0.33), (-5.2, 0.05, 0.52, 0.46, 0.52), (-3.0, 0.08, 0.76, 0.56, 0.62), (1.2, 0.10, 1.08, 0.64, 0.92),
             (5.2, 0.10, 1.05, 0.56, 0.66), (6.7, 0.10, 0.98, 0.44, 0.48)],
         lambda i, b: RADOME if i == 0 else PALE if b in (LOWER, BOTTOM) else G2 if b in (TOP, UPPER) and i > 2 else G, tail=DARK)
    m.loft([(-5.8, 0, 0.36, 0.20, 0.05, 0.02), (-4.9, 0, 0.42, 0.35, 0.56, 0.02), (-3.8, 0, 0.46, 0.38, 0.62, 0.02), (-2.0, 0, 0.55, 0.22, 0.12, 0.02)],
           lambda i, k: (GLASS if i < 2 else G2) if k in (0, 1, 5, 6, 7) else None, 8, cap=False)
    # chin intake: a box with a dark mouth
    x0, x1, yt, yb = 0.62, 0.78, -0.42, -1.0
    m.face([(-x0, yt, -3.9), (x0, yt, -3.9), (x0, yb, -3.5), (-x0, yb, -3.5)], (24, 26, 32), out=(0, 0, -1))
    m.face([(-x0, yb, -3.5), (x0, yb, -3.5), (x1, -0.98, 1.6), (-x1, -0.98, 1.6)], PALE, out=(0, -1, 0))
    m.face([(-x1, -0.98, 1.6), (x1, -0.98, 1.6), (x1, -0.55, 4.4), (-x1, -0.55, 4.4)], PALE, out=(0, -1, 0.1))
    s = len(m.faces)
    m.face([(x0, yt, -3.9), (x0, yb, -3.5), (x1, -0.98, 1.6), (x1, -0.10, 1.6)], G, out=(1, 0, 0))
    m.face([(x1, -0.10, 1.6), (x1, -0.98, 1.6), (x1, -0.55, 4.4)], G, out=(1, 0, 0))
    m.wing((0.0, -0.10, -3.3, 8.7), (5.35, -0.22, 3.7, 1.55), 0.035, G, PALE, edge=G2, split=(2.6, -0.16, 0.1, 5.2))
    m.wing((0.50, 0.22, -5.5, 1.55), (2.15, 0.06, -4.2, 0.55), 0.04, G, PALE, edge=G2)
    for i, (z0, z1) in enumerate(((2.6, 3.4), (3.4, 5.4))):          # wing-tip pods
        a, b = (0.03, 0.15) if i == 0 else (0.15, 0.12)
        for u, v, o in (((-1, 1), (1, 1), (0, 1, 0)), ((1, 1), (1, -1), (1, 0, 0)), ((1, -1), (-1, -1), (0, -1, 0)), ((-1, -1), (-1, 1), (-1, 0, 0))):
            m.face([(5.42 + u[0] * a, -0.22 + u[1] * a, z0), (5.42 + v[0] * a, -0.22 + v[1] * a, z0), (5.42 + v[0] * b, -0.22 + v[1] * b, z1), (5.42 + u[0] * b, -0.22 + u[1] * b, z1)], G2, out=o)
    for z0, z1, a, b, c in ((6.7, 7.7, 0.44, 0.33, (84, 80, 78)),):
        for k in range(6):
            t0, t1 = math.pi * (2 * k + 1) / 6, math.pi * (2 * k + 3) / 6
            m.face([(0.49 + q * math.sin(t), 0.08 + q * math.cos(t), z) for t, q, z in ((t0, a, z0), (t0, b, z1), (t1, b, z1), (t1, a, z0))], c, out=(math.sin((t0 + t1) / 2), math.cos((t0 + t1) / 2), 0))
        q = [(0.49 + b * math.sin(math.pi * (2 * k + 1) / 6), 0.08 + b * math.cos(math.pi * (2 * k + 1) / 6), z1 - 0.12) for k in range(6)]
        m.face(q[:4], (28, 24, 24), out=(0, 0, 1))
        m.face([q[3], q[4], q[5], q[0]], (28, 24, 24), out=(0, 0, 1))
    m.face([(3.1, 0.02, 2.2), (3.1, 0.02, 3.2), (4.1, -0.03, 3.2), (4.1, -0.03, 2.2)], (112, 128, 176), out=(0, 1, 0))      # pale roundel
    m.face([(3.4, 0.04, 2.5), (3.4, 0.04, 2.9), (3.8, 0.02, 2.9), (3.8, 0.02, 2.5)], (184, 112, 112), out=(0, 1, 0))
    if gear:
        leg(m, 1.9, -0.25, 0.75, -1.95, 0.34, 0.13, lean=0.3)
    m.mirror_x(s)
    if gear:
        leg(m, 0, -0.9, -4.3, -1.95, 0.24, 0.10)
    m.fin([(0.60, 0.9), (3.35, 5.1), (3.35, 6.5), (0.50, 6.1)], G, 0.08)
    m.fin([(2.35, 4.35), (2.75, 4.85), (2.75, 5.45), (2.35, 5.45)], (184, 112, 112), 0.11)
    return m


CANOPY = (0, 1, 5, 6, 7)                         # the faces of an eight-sided loft that look up or sideways


def twinstar(gear):
    m = Mesh()
    W, BLUE, GREY, BELLY = (248, 248, 248), (40, 88, 152), (168, 176, 184), (208, 212, 216)
    m.loft([(-2.80, 0, -0.18, 0.07, 0.06, 0.06), (-2.35, 0, -0.14, 0.36, 0.28, 0.32), (-1.40, 0, -0.04, 0.56, 0.42, 0.50), (0.4, 0, 0.0, 0.60, 0.44, 0.54),
            (1.9, 0, 0.10, 0.40, 0.42, 0.40), (3.2, 0, 0.18, 0.16, 0.20, 0.20), (5.7, 0, 0.30, 0.07, 0.10, 0.10)],
           lambda i, k: BELLY if k in (3, 4) else BLUE if k in (2, 5) and i > 0 else W, 8, squareness=0.4)
    m.loft([(-1.55, 0, 0.26, 0.34, 0.08, 0.02), (-0.70, 0, 0.30, 0.52, 0.66, 0.02), (0.45, 0, 0.32, 0.52, 0.66, 0.02), (1.0, 0, 0.32, 0.47, 0.56, 0.02), (2.2, 0, 0.34, 0.22, 0.12, 0.02)],
           lambda i, k: (GLASS if i < 2 else W) if k in CANOPY else None, 8, cap=False)
    s = len(m.faces)
    m.wing((0.40, -0.40, -0.62, 1.60), (6.60, 0.02, -0.08, 0.78), 0.075, W, BELLY, split=(5.4, -0.06, -0.22, 1.02), tipcol=BLUE)
    m.face([(6.60, 0.02, 0.05), (6.74, 0.62, 0.52), (6.74, 0.62, 0.80), (6.60, 0.02, 0.68)], BLUE, True)
    m.loft([(-2.10, 1.75, -0.16, 0.07, 0.07, 0.07), (-1.80, 1.75, -0.16, 0.30, 0.26, 0.28), (-0.70, 1.75, -0.20, 0.36, 0.30, 0.38), (0.75, 1.75, -0.22, 0.28, 0.20, 0.28), (1.65, 1.75, -0.18, 0.05, 0.06, 0.07)],
           lambda i, k: DARK if i == 0 else BELLY if k in (2, 3) else W if k in (0, 5) else GREY, 6)
    m.wing((0.03, 1.68, 4.98, 0.85), (1.62, 1.68, 5.14, 0.58), 0.06, W, W, tipcol=BLUE)
    if gear:
        leg(m, 1.45, -0.45, 0.40, -1.15, 0.24, 0.08)
    m.mirror_x(s)
    m.fin([(0.30, 4.40), (0.95, 4.72), (0.95, 5.85), (0.18, 5.80)], W)
    m.fin([(0.95, 4.72), (1.68, 5.08), (1.68, 5.82), (0.95, 5.85)], BLUE)
    if gear:
        leg(m, 0, -0.40, -1.75, -1.15, 0.20, 0.07)
    return m


def insignia(m, at, r, out):
    """American star and bar.  at(u, v, lift) -> point on the skin, u to the right and v up as one looks at it; r: radius of the disc."""
    NAVY, WHITE = (32, 48, 88), (248, 248, 248)
    c = lambda k, q=1.0, n=8, o=0.5: (q * r * math.sin(2 * math.pi * (k + o) / n), q * r * math.cos(2 * math.pi * (k + o) / n))
    o = [c(k) for k in range(8)]
    for q in ((0, 1, 2, 3), (3, 4, 7, 0), (4, 5, 6, 7)):
        m.face([at(*o[k], 0.030) for k in q], NAVY, out=out)
    for e in (1, -1):
        m.face([at(e * r * u, r * v, 0.034) for u, v in ((0.90, 0.28), (1.95, 0.28), (1.95, -0.28), (0.90, -0.28))], WHITE, out=out)
    P, I = [c(k, 0.98, 5, 0) for k in range(5)], [c(k, 0.98 * 0.382, 5, 0.5) for k in range(5)]
    for t in ((P[1], P[4], I[2]), (P[0], P[2], I[3]), (P[0], P[3], I[1])):          # three triangles make a five-pointed star
        m.face([at(*v, 0.046) for v in t], WHITE, out=out)


def letters(m, at, text, h, ink, skin, out):
    """Code letters as blocks with holes, centred on (0, 0)."""
    block = lambda x0, y0, x1, y1: ((x0, y0), (x1, y0), (x1, y1), (x0, y1))
    SHAPE = {"B": ([block(0, 0, .6, 1)], [block(.2, .58, .42, .82), block(.2, .18, .42, .42)]), "R": ([block(0, 0, .6, 1)], [block(.2, .58, .42, .82), block(.22, 0, .40, .36)]),
             "7": ([block(0, .8, .6, 1), ((.12, 0), (.34, 0), (.6, .8), (.36, .8))], [])}
    x = -(len(text) * 0.78 - 0.18) / 2
    for t in text:
        for faces, col, lift in ((SHAPE[t][0], ink, 0.030), (SHAPE[t][1], skin, 0.042)):
            for f in faces:
                m.face([at((x + u) * h, (v - 0.5) * h, lift) for u, v in f], col, out=out)
        x += 0.78


def mustang(gear):
    """P-51D-5 44-13357 "Tika IV" of the 361st Fighter Group, 1944: bare metal, yellow nose, dark blue tips, stripes left under the tail."""
    m = Mesh()
    A, Y, OLIVE, S, NAVY, W, INK = (204, 208, 212), (236, 176, 56), (60, 62, 52), (172, 176, 184), (36, 56, 84), (240, 240, 236), (26, 26, 30)
    secs = [(-3.80, 0, 0.0, 0.06, 0.06, 0.06), (-3.20, 0, 0.0, 0.37, 0.37, 0.40), (-2.75, 0, 0.0, 0.41, 0.41, 0.49), (-0.45, 0, 0.0, 0.46, 0.49, 0.65), (0.30, 0, 0.0, 0.46, 0.50, 0.66), (0.62, 0, 0.0, 0.45, 0.50, 0.94),
            (2.0, 0, 0.05, 0.36, 0.45, 0.70), (3.5, 0, 0.13, 0.24, 0.32, 0.31), (5.9, 0, 0.26, 0.06, 0.13, 0.11)]

    def cut(z):                                              # the fuselage's section at z
        i = max(k for k in range(len(secs) - 1) if secs[k][0] <= z)
        q = (z - secs[i][0]) / (secs[i + 1][0] - secs[i][0])
        return tuple(u + (v - u) * q for u, v in zip(secs[i], secs[i + 1]))

    def skin(e, zc, yc):                                     # places things on its side: e = -1 left, 1 right
        def at(u, v, lift):
            z, _, cy, w, ht, hb = cut(zc - e * u)
            ring = [(w * math.sin(t), cy + (ht if math.cos(t) > 0 else hb) * math.cos(t)) for t in (math.pi * (2 * k + 1) / 8 for k in range(4))]
            y = min(max(yc + v, ring[3][1]), ring[0][1])
            for (x0, y0), (x1, y1) in zip(ring, ring[1:]):
                if y1 <= y <= y0:
                    return (e * (x0 + (x1 - x0) * (y0 - y) / (y0 - y1) + lift), y, z)
        return at
    m.loft(secs, lambda i, k: Y if i < 2 else None if i == 6 and k in (2, 3, 4, 5) else OLIVE if i == 2 and k in (0, 6, 7) else DARK if i == 4 and k in (3, 4) else S if k in (2, 3, 4, 5) else A, 8)
    m.loft([cut(2.0 + 0.375 * k) for k in range(4)] + [secs[7]], lambda i, k: (INK if i % 2 == 0 else W) if k in (2, 3, 4, 5) else None, 8, cap=False)
    m.loft([(-0.65, 0, 0.40, 0.22, 0.08, 0.02), (-0.15, 0, 0.42, 0.31, 0.48, 0.02), (0.65, 0, 0.42, 0.29, 0.46, 0.02), (2.0, 0, 0.42, 0.09, 0.06, 0.02)],
           lambda i, k: GLASS if k in CANOPY else None, 8, cap=False)
    s = len(m.faces)
    root, split, tip = (0.17, -0.49, -1.35, 2.72), (4.95, -0.04, -0.62, 1.37), (5.55, 0.02, -0.52, 1.20)
    m.wing(root, tip, 0.055, A, S, split=split, tipcol=NAVY)
    m.wing((0.04, 0.36, 4.45, 1.15), (1.98, 0.36, 4.78, 0.62), 0.05, A, S)
    if gear:
        m.strut((1.95, -0.42, -0.80), (1.80, -1.38, -0.75), 0.14, S)
        m.wheel(1.80, -1.42, -0.75, 0.33, 0.10)
    m.mirror_x(s)
    m.fin([(0.34, 3.40), (0.62, 4.40), (0.62, 5.98), (0.10, 6.02)], A)
    m.fin([(0.62, 4.40), (1.40, 4.94), (1.43, 5.76), (0.62, 5.98)], A)
    m.fin([(1.40, 4.94), (1.52, 5.02), (1.56, 5.72), (1.43, 5.76)], NAVY)
    m.strut((0, 0.08, 4.95), (0, -0.28, 5.08), 0.09, S)
    m.wheel(0, -0.30, 5.10, 0.13, 0.05)
    for e in (-1, 1):
        insignia(m, skin(e, 2.62, 0.03), 0.25, (e, 0, 0))
        letters(m, skin(e, 1.62, -0.02), "B7", 0.42, INK, A, (e, 0, 0))
        letters(m, skin(e, 3.34, 0.12), "R", 0.26, INK, A, (e, 0, 0))
        at = skin(e, -1.75, 0.10)
        m.face([at(u, v, 0.03) for u, v in ((-0.62, 0.05), (0.62, 0.05), (0.62, -0.03), (-0.62, -0.03))], (92, 76, 64), out=(e, 0, 0))      # exhausts
        m.face([at(u, v, 0.03) for u, v in ((-0.55, -0.12), (0.62, -0.12), (0.62, -0.24), (-0.55, -0.24))], INK, out=(e, 0, 0))              # the name

    def wing(e, up):                                         # on the flat behind the thickest part: left wing on top, right wing underneath
        def at(u, v, lift):
            x, z = 3.45 + e * u * (1 if up else -1), 0.34 - v
            q = (x - root[0]) / (split[0] - root[0])
            y, le, c = (root[i] + (split[i] - root[i]) * q for i in (1, 2, 3))
            k, t = (0.3, 0.055) if up else (0.35, -0.055 * 0.45)
            y += t * c * min(1, (le + c - z) / (c * (1 - k)))
            return (e * x, y + (lift if up else -lift), z)
        return at
    insignia(m, wing(-1, True), 0.46, (0, 1, 0))
    insignia(m, wing(1, False), 0.46, (0, -1, 0))
    return m


def mosquito(gear):
    m = Mesh()
    G, B, S, SKY = (88, 104, 72), (112, 120, 128), (152, 168, 176), (200, 208, 176)
    m.loft([(-4.35, 0, -0.06, 0.10, 0.10, 0.10), (-3.85, 0, -0.02, 0.46, 0.42, 0.44), (-2.6, 0, 0.04, 0.66, 0.62, 0.70), (-0.4, 0, 0.08, 0.70, 0.76, 0.76), (2.4, 0, 0.14, 0.60, 0.66, 0.64),
            (4.9, 0, 0.24, 0.37, 0.43, 0.42), (5.4, 0, 0.26, 0.32, 0.38, 0.37), (8.0, 0, 0.38, 0.06, 0.14, 0.12)],
           lambda i, k: SKY if i == 5 else S if k in (3, 4) else (G if (i + (k > 3)) % 2 else B), 8)
    m.loft([(-2.65, 0, 0.55, 0.30, 0.08, 0.02), (-2.0, 0, 0.60, 0.54, 0.58, 0.02), (-0.75, 0, 0.66, 0.52, 0.54, 0.02), (0.35, 0, 0.74, 0.28, 0.08, 0.02)],
           lambda i, k: GLASS if k in CANOPY else None, 8, cap=False)
    s = len(m.faces)
    sec = [(0.45, -0.06, -1.45, 4.00), (3.3, 0.14, -1.25, 3.20), (6.2, 0.36, -0.95, 2.15), (8.25, 0.52, -0.45, 0.95)]
    for i in range(3):
        m.wing(sec[i], sec[i + 1], 0.055, (G, B, G)[i], S)
    m.loft([(-3.75, 2.45, -0.10, 0.07, 0.07, 0.07), (-3.30, 2.45, -0.10, 0.40, 0.40, 0.42), (-1.5, 2.45, -0.14, 0.47, 0.47, 0.64), (1.2, 2.45, -0.14, 0.42, 0.36, 0.50), (3.25, 2.45, -0.02, 0.06, 0.08, 0.10)],
           lambda i, k: DARK if i == 0 else S if k in (2, 3) else (G if i % 2 else B), 6)
    m.face([(5.05, 0.42, -0.55), (5.05, 0.42, 0.55), (6.15, 0.50, 0.55), (6.15, 0.50, -0.55)], (40, 56, 120), out=(0, 1, 0))
    m.face([(5.38, 0.46, -0.22), (5.38, 0.46, 0.22), (5.82, 0.50, 0.22), (5.82, 0.50, -0.22)], (184, 48, 40), out=(0, 1, 0))
    m.wing((0.05, 0.42, 6.05, 1.70), (3.10, 0.42, 6.75, 0.80), 0.05, G, S)
    if gear:
        m.strut((2.45, -0.45, -0.85), (2.45, -1.45, -1.00), 0.30, STEEL)
        m.wheel(2.45, -1.45, -1.00, 0.50, 0.17)
    m.mirror_x(s)
    m.fin([(0.55, 5.45), (2.45, 6.85), (2.55, 7.55), (0.25, 8.35)], G)
    m.fin([(1.15, 6.55), (1.70, 6.55), (1.70, 7.15), (1.15, 7.15)], (184, 48, 40), 0.09)
    m.strut((0, 0.26, 7.25), (0, -0.02, 7.38), 0.12, S)
    m.wheel(0, -0.05, 7.40, 0.19, 0.07)
    return m


# propeller disc centre (y, z), radius, for each flyable aircraft
PROPS = [(-0.05, -1.80, 0.85), (-0.05, -2.02, 0.88), (0.0, -2.30, 0.93), None, (0.0, -2.40, 1.02), (0.0, -1.92, 0.95), (0.02, -4.05, 1.62)]


def pack_file(models, prop=lambda i: None, name="model"):
    head, body = [], b""
    off = 4 + len(models) * 20
    for i, m in enumerate(models):
        d, n = display_list(m, 7 if name == "model" and i == 14 else 5)
        p = prop(i) or (0, 0, 0)
        head.append(struct.pack("<II3hHI", off + len(body), n, *(round(v * UNIT) for v in p), getattr(m, "scale", 1), len(d)))
        body += d
        print(f"  {name} {i}: {n} polygons")
    return struct.pack("<I", len(models)) + b"".join(head) + body


def build():
    models = [c42(), c152(), pa28(), ask21(), chipmunk(), pitts(), spitfire(True), spitfire(False), parked((200, 40, 32)), parked((32, 72, 160)), bf109(), he111(), airman(False), airman(True), canopy(), dakota()]
    models += [shrink(q) for q in (croft(), wigmore(), berrington(), ludlow(), stokesay(), domes(), cathedral(98, 26, 50, (200, 164, 140), True), cathedral(126, 27, 62, (196, 176, 144), True), dam())]
    return pack_file(models, lambda i: PROPS[i] if i < 7 else PROPS[6] if i == 7 else (0.0, -2.85, 1.45) if i == 10 else (-0.35, -5.05, 1.70) if i == 11 else (-0.65, -5.75, 1.75) if i == 15 else None)


TWINS = {10: (-0.16, -2.02, 0.94), 12: (0.0, -3.50, 1.68), 14: (-0.10, -3.55, 1.80)}      # propellers of the ones below


def build_craft():
    """A file of their own, wheels down and wheels up in turn: the game only keeps the one that is being flown in memory."""
    return pack_file([q(g) for q in (citation, bae146, a320, jumbo, typhoon, twinstar, mustang, mosquito) for g in (True, False)], TWINS.get, "craft")
