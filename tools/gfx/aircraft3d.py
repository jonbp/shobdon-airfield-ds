"""Tiny software renderer plus parametric aircraft, shaded in flat poster tones.

Body axes: +x nose, +y starboard, +z up. Units are metres.
"""
import math

import numpy as np

from gfxlib import C, mix

# ---------------------------------------------------------------- materials: shadow, mid, light, highlight
TONES = {
    "cream": [(120, 120, 128), (192, 176, 152), (240, 224, 184), (248, 248, 224)],
    "red": [(88, 16, 32), (152, 32, 32), (208, 48, 32), (240, 104, 56)],
    "green": [(8, 32, 32), (16, 56, 48), (32, 96, 64), (88, 144, 88)],
    "glass": [(24, 48, 72), (40, 80, 112), (80, 144, 176), (184, 224, 232)],
    "dark": [(16, 16, 24), (32, 32, 40), (56, 64, 72), (104, 112, 120)],
    "metal": [(72, 80, 88), (128, 136, 144), (184, 192, 192), (248, 248, 240)],
    "white": [(136, 144, 160), (192, 200, 208), (232, 232, 224), (248, 248, 248)],
}
MATS = list(TONES)


class Mesh:
    def __init__(self):
        self.tris, self.nrm, self.part = [], [], []

    def grid(self, P, part, flip=False):
        """P: (m, n, 3) lattice -> smooth-shaded quads."""
        P = np.asarray(P, float)
        du = np.gradient(P, axis=0)
        dv = np.gradient(P, axis=1)
        N = np.cross(du, dv)
        N /= np.maximum(np.linalg.norm(N, axis=2, keepdims=True), 1e-9)
        if flip:
            N = -N
        m, n = P.shape[:2]
        for i in range(m - 1):
            for j in range(n - 1):
                q = [(i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1)]
                for t in ((0, 1, 2), (0, 2, 3)):
                    self.tris.append([P[q[k]] for k in t])
                    self.nrm.append([N[q[k]] for k in t])
                    self.part.append(part)

    def loft(self, secs, part, n=28, cap=True):
        """secs: (x, zc, halfwidth, halfheight, exponent)."""
        a = np.linspace(0, 2 * math.pi, n + 1)
        rows = []
        for x, zc, hw, hh, e in secs:
            c, s = np.cos(a), np.sin(a)
            y = hw * np.sign(c) * np.abs(c) ** (2 / e)
            z = zc + hh * np.sign(s) * np.abs(s) ** (2 / e)
            rows.append(np.stack([np.full_like(y, x), y, z], 1))
        if cap:
            for k, pos in ((0, 0), (-1, len(rows) + 1)):
                x, zc = secs[k][0], secs[k][1]
                r = np.tile([x, 0, zc], (n + 1, 1)).astype(float)
                rows.insert(pos, r + (rows[k if k == 0 else -1] - r) * 1e-3)
        self.grid(np.array(rows), part, flip=False)

    def surface(self, stations, part, t=.12, n=10, vertical=False):
        """Flying surface. stations: (span, x_le, x_te, height). Aerofoil section with thickness t."""
        u = (1 - np.cos(np.linspace(0, math.pi, n))) / 2
        th = 5 * t * (.2969 * np.sqrt(u) - .126 * u - .3516 * u ** 2 + .2843 * u ** 3 - .1036 * u ** 4)
        loop_u = np.r_[u[::-1], u[1:]]
        loop_z = np.r_[th[::-1], -th[1:] * .6]
        rows = []
        for sp, le, te, h in stations:
            c = le - te
            x = le - loop_u * c
            z = loop_z * c
            rows.append(np.stack([x, z, np.full_like(x, h)], 1) if vertical else np.stack([x, np.full_like(x, sp), h + z], 1))
        # closed tips
        for k in (0, -1):
            m = rows[k].mean(0)
            r = m + (rows[k] - m) * 1e-3
            rows.insert(0 if k == 0 else len(rows), r)
        self.grid(np.array(rows), part)

    def tube(self, p, q, r, part, chord=None, n=8):
        """Rod from p to q; chord stretches the section along x (streamlined strut)."""
        p, q = np.asarray(p, float), np.asarray(q, float)
        d = q - p
        a = np.cross(d, [1, 0, 0]); a /= np.linalg.norm(a)
        b = np.array([1., 0, 0]) if abs(d[0]) < np.linalg.norm(d) * .9 else np.cross(d, a) / np.linalg.norm(np.cross(d, a))
        ang = np.linspace(0, 2 * math.pi, n + 1)
        ring = np.outer(np.cos(ang), a) * r + np.outer(np.sin(ang), b) * (chord or r)
        self.grid(np.array([p + ring, q + ring]), part)

    def wheel(self, c, r, w, part):
        a = np.linspace(0, 2 * math.pi, 21)
        rows = [np.stack([c[0] + k * r * np.cos(a), np.full(21, c[1] + y), c[2] + k * r * np.sin(a)], 1)
                for k, y in ((.01, -w * .8), (.8, -w), (1, -w * .5), (1, w * .5), (.8, w), (.01, w * .8))]
        self.grid(np.array(rows), part)

    def arrays(self):
        return np.array(self.tris), np.array(self.nrm), np.array(self.part)


def trainer():
    """High-wing two-seat trainer (generic, C152-flavoured)."""
    m = Mesh()
    m.loft([(2.28, .02, .30, .27, 2.4), (2.22, .02, .42, .36, 2.6), (1.9, .02, .50, .43, 2.8), (1.2, -.02, .54, .50, 3.0),
            (.95, -.03, .55, .53, 3.0), (.35, .19, .56, .78, 3.2), (-.2, .20, .56, .79, 3.2), (-.9, .20, .53, .74, 3.0), (-1.5, .20, .44, .60, 2.6),
            (-2.4, .20, .30, .40, 2.3), (-3.4, .22, .17, .24, 2.1), (-4.35, .26, .05, .12, 2)], "fus", n=40)
    for s in (1, -1):
        st = [(0, .42, -1.2, .98), (2.6, .42, -1.2, 1.05), (4.9, .22, -.95, 1.12), (5.1, .1, -.85, 1.13)]
        m.surface([(s * a, b, c, h) for a, b, c, h in st][::s], "wing", t=.13)
        st = [(0, -3.45, -4.4, .30), (1.45, -3.7, -4.45, .30), (1.55, -3.8, -4.4, .30)]
        m.surface([(s * a, b, c, h) for a, b, c, h in st][::s], "tail", t=.10)
        m.tube((.05, s * .52, -.42), (-.05, s * 2.55, .98), .045, "strut", chord=.11)
        m.tube((-.55, s * .45, -.52), (-.65, s * 1.12, -1.08), .05, "strut", chord=.12)
        m.wheel((-.65, s * 1.2, -1.12), .27, .10, "tyre")
    m.surface([(0, -2.7, -4.35, .40), (0, -3.35, -4.6, .75), (0, -3.95, -4.75, 1.50), (0, -4.1, -4.75, 1.58)], "fin", t=.09, vertical=True)
    m.tube((1.75, 0, -.4), (1.85, 0, -1.0), .05, "strut")
    m.wheel((1.9, 0, -1.12), .24, .09, "tyre")
    m.loft([(2.62, .02, .02, .02, 2), (2.55, .02, .09, .09, 2), (2.42, .02, .15, .15, 2), (2.28, .02, .18, .18, 2)], "spin", n=16)
    return m


def trainer_mat(part, P):
    x, y, z = P[:, 0], P[:, 1], P[:, 2]
    M = MATS.index
    out = np.full(len(x), M("cream"))
    if part == "fus":
        lo = np.interp(x, [-4.4, -1.5, 1.2, 2.3], [.18, -.02, -.10, -.06])
        hi = np.interp(x, [-4.4, -1.5, 1.2, 2.3], [.34, .26, .14, .10])
        out[(z > lo) & (z < hi)] = M("red")
        out[z < lo - .07] = M("green")
        belt = .40
        glass = (z > belt) & (x < .93) & (x > -1.45) & (z < .86)
        ay = np.abs(y)
        screen = glass & (x > .33) & (ay < .50)
        side = glass & (x < .27) & (x > -.52) & (ay > .3)
        rear = glass & (x < -.62) & (x > -1.3) & (ay > .2) & (z < np.interp(x, [-1.3, -.6], [.66, .84]))
        quarter = glass & (x >= .33) & (ay >= .50)
        out[screen | side | rear | quarter] = M("glass")
        out[(x > 2.21) & (z < .12) & (z > -.12) & (np.abs(y) > .17) & (np.abs(y) < .38)] = M("dark")
    elif part == "wing":
        out[np.abs(y) > 4.25] = M("red")
    elif part in ("tail",):
        out[np.abs(y) > 1.15] = M("red")
    elif part == "fin":
        out[z > .72] = M("red")
        out[(z > 1.06) & (z < 1.22)] = M("cream")
    elif part == "tyre":
        out[:] = M("dark")
        c = np.where(x > .5, 1.9, -.65)
        out[np.hypot(x - c, z + 1.12) < .13] = M("metal")
    elif part == "strut":
        out[:] = M("cream")
    elif part == "spin":
        out[:] = M("red")
    return out


def rot(yaw=0, pitch=0, roll=0):
    """Body->world. yaw clockwise from +x seen from above, pitch nose-up, roll starboard-down (degrees)."""
    a, b, c = map(math.radians, (yaw, pitch, roll))
    Rz = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
    Ry = np.array([[math.cos(b), 0, -math.sin(b)], [0, 1, 0], [math.sin(b), 0, math.cos(b)]])
    Rx = np.array([[1, 0, 0], [0, math.cos(c), math.sin(c)], [0, -math.sin(c), math.cos(c)]])
    return Rz @ Ry @ Rx


def render(mesh, matfn, R, w, h, scale, cx, cy, dist=30.0, sun=(-.5, -.45, .75), ambient=.0, levels=(.18, .50, .86), tones=TONES):
    """Render to (rgb float h,w,3; mask bool). World: camera looks along +y; x is right, z is up.

    scale: pixels per metre at the aircraft; cx, cy: screen position of the origin.
    """
    T, N, part = mesh.arrays()
    Pw = T @ R.T
    Nw = N @ R.T
    k = dist / (dist + Pw[..., 1])
    sx = cx + Pw[..., 0] * scale * k
    sy = cy - Pw[..., 2] * scale * k
    depth = Pw[..., 1]
    zb = np.full((h, w), 1e9)
    nb = np.zeros((h, w, 3)); ob = np.zeros((h, w, 3)); pb = np.full((h, w), -1)
    names = sorted(set(part))
    pid = np.array([names.index(p) for p in part])
    for t in range(len(T)):
        xs, ys = sx[t], sy[t]
        x0, x1 = max(int(xs.min()), 0), min(int(xs.max()) + 1, w - 1)
        y0, y1 = max(int(ys.min()), 0), min(int(ys.max()) + 1, h - 1)
        if x0 > x1 or y0 > y1:
            continue
        den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
        if abs(den) < 1e-9:
            continue
        gy, gx = np.mgrid[y0:y1 + 1, x0:x1 + 1] + .5
        a = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
        b = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
        c = 1 - a - b
        ins = (a >= -1e-6) & (b >= -1e-6) & (c >= -1e-6)
        if not ins.any():
            continue
        d = a * depth[t, 0] + b * depth[t, 1] + c * depth[t, 2]
        zs = zb[y0:y1 + 1, x0:x1 + 1]
        ins &= d < zs
        if not ins.any():
            continue
        zs[ins] = d[ins]
        A = np.stack([a[ins], b[ins], c[ins]], 1)
        nb[y0:y1 + 1, x0:x1 + 1][ins] = A @ Nw[t]
        ob[y0:y1 + 1, x0:x1 + 1][ins] = A @ T[t]
        pb[y0:y1 + 1, x0:x1 + 1][ins] = pid[t]
    mask = pb >= 0
    n = nb / np.maximum(np.linalg.norm(nb, axis=2, keepdims=True), 1e-9)
    n = np.where((n[..., 1:2] > 0), -n, n)          # face the camera (two-sided)
    L = np.array(sun, float); L /= np.linalg.norm(L)
    lam = (n @ L) * (1 - ambient) + ambient
    band = np.digitize(lam, levels)
    mat = np.zeros((h, w), int)
    for i, nm in enumerate(names):
        s = pb == i
        if s.any():
            mat[s] = matfn(nm, ob[s])
    lut = np.array([tones[m] for m in MATS], float)
    rgb = lut[mat, band]
    return rgb, mask, dict(n=n, obj=ob, mat=mat, lam=lam, part=pb, names=names, depth=zb)


if __name__ == "__main__":
    import os                                       # a preview from six sides
    from PIL import Image
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../build")
    os.makedirs(out, exist_ok=True)
    m = trainer()
    tiles = []
    for yaw, pitch, roll in ((200, 6, -14), (150, 4, 12), (245, 5, 10), (30, 8, -20), (330, 5, 15), (270, 5, 12)):
        rgb, mask, _ = render(m, trainer_mat, rot(yaw, pitch, roll), 640, 400, 55, 320, 190)
        im = np.where(mask[..., None], rgb, (120, 184, 208)).astype(np.uint8)
        tiles.append(im)
    im = np.vstack([np.hstack(tiles[:3]), np.hstack(tiles[3:])])
    Image.fromarray(im).save(os.path.join(out, "aircraft3d.png"))
