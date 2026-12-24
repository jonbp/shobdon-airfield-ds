"""The poster landscape: sky, Marches hills, patchwork fields and the airfield.

Everything is computed per sub-pixel in final-pixel coordinates so the same scene serves the
256x192 title and the large logo emblem.
"""
import math

import numpy as np

from gfxlib import C, Canvas, bez, mix, rng


def hash01(a, b, seed=0):
    a = np.asarray(a).astype(np.int64); b = np.asarray(b).astype(np.int64)
    h = (a * 374761393 + b * 668265263 + seed * 974711) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65536.0


def ridge(x, seed, amp, wl):
    r = rng(seed)
    y = np.zeros_like(x, float)
    for k in range(4):
        y += np.sin(x / wl * 2 ** k + r.uniform(0, 6.28)) * amp / 1.9 ** k
    return y


class Scene:
    def __init__(self, cv, horizon=94, f=230.0, height=62.0, vx=128, field_seed=5):
        self.cv, self.hy, self.f, self.H, self.vx = cv, horizon, f, height, vx
        self.x, self.y = cv.grid()
        self.seed = field_seed

    # ground (X right, Y ahead, Z up) -> screen
    def proj(self, X, Y, Z=0.0):
        return (self.vx + self.f * X / Y, self.hy + self.f * (self.H - Z) / Y)

    def gpoly(self, pts, c):
        self.cv.poly([self.proj(*p) for p in pts], c)

    # ------------------------------------------------------------ sky
    def sky(self, sun=(58, 96), rays=26):
        x, y = self.x, self.y
        stops = [(0, (64, 136, 168)), (18, (88, 160, 184)), (34, (120, 184, 192)), (50, (160, 208, 200)),
                 (64, (208, 224, 192)), (76, (240, 224, 168)), (86, (248, 208, 136))]
        img = np.zeros(x.shape + (3,))
        k = self.hy / 94.0
        r = np.hypot((x - sun[0]) * .16, y - sun[1])      # bands bow gently around the sun
        yy = sun[1] - r
        for y0, c in stops:
            img[yy >= y0 * k] = c
        img[yy < 0] = stops[0][1]
        ang = np.arctan2(sun[1] - y, x - sun[0])
        ray = (np.floor(ang / math.pi * rays) % 2 == 0)
        lift = np.where(ray, 9.0, -3.0) * np.clip((sun[1] + 4 - y) / 30, 0, 1)
        img += lift[..., None] * np.array([1.1, 1.0, .75])
        d = np.hypot(x - sun[0], y - sun[1])
        img[d < 15 * k] = (248, 232, 168)
        img[d < 10.5 * k] = (248, 248, 216)
        self.cv.masked(np.ones(x.shape, bool), np.clip(img, 0, 248))

    def cloud(self, cx, base, s, tones=((248, 240, 216), (216, 216, 200), (176, 200, 200))):
        x, y = self.x, self.y
        puffs = [(-1.9, .28, .42), (-1.25, .55, .62), (-.45, .95, .85), (.45, .75, .78), (1.2, .45, .6), (1.85, .22, .4)]
        def blob(dx, dy, g):
            m = np.zeros(x.shape, bool)
            for px, py, r in puffs:
                m |= np.hypot(x - cx - px * s - dx, (y - base + py * s * .62 - dy) * 1.12) < r * s * g
            return m & (y < base)
        body = blob(0, 0, 1)
        self.cv.masked(body, tones[1])
        self.cv.masked(body & blob(-s * .16, -s * .16, .97), tones[0])
        self.cv.masked(body & (y > base - s * .22) & ~blob(0, -s * .42, 1), tones[2])

    # ------------------------------------------------------------ hills
    def hill(self, top, amp, wl, seed, lit, shade, wood=None, skew=1.6, tree=0.0, patches=None):
        x, y = self.x, self.y
        prof = top - ridge(x, seed, amp, wl)
        if tree:
            prof = prof - tree * np.abs(np.sin(x * 1.9 + 2.0 * np.sin(x * .7))) - tree * .6 * np.abs(np.sin(x * .83 + 1))
        m = (y > prof) & (y < self.hy + 9)
        dep = y - prof
        xs = x - dep * skew
        slope = ridge(xs + .5, seed, amp, wl) - ridge(xs - .5, seed, amp, wl)
        self.cv.masked(m, lit)
        self.cv.masked(m & (slope < 0), shade)
        if patches:
            for cx, w, dy, h, col in patches:
                t = (x - cx) / w
                e = np.abs(t) < 1 - .25 * np.abs(np.sin(cx + y))
                self.cv.masked(m & e & (dep > dy + t * 1.2) & (dep < dy + h * (1 - t * t * .5) + t), col)
        if wood:
            w2 = (np.sin(x * .16 + seed) + np.sin(x * .071 + seed * 2) + dep * .10) > .55
            tex = np.sin(x * 2.2 + 1.7 * np.sin(dep * 1.3)) + np.sin(dep * 2.6 + x * .5) > .75
            self.cv.masked(m & w2, wood[0])
            self.cv.masked(m & w2 & tex, wood[1])

    # ------------------------------------------------------------ patchwork
    def fields(self, clear=None, rot=17.0, cw=74.0, rh=52.0, hedge=2.6):
        x, y = self.x, self.y
        g = y > self.hy + .35
        Y = np.where(g, self.f * self.H / np.maximum(y - self.hy, .3), 1e6)
        X = (x - self.vx) * Y / self.f
        a = math.radians(rot)
        U = X * math.cos(a) + Y * math.sin(a)
        V = -X * math.sin(a) + Y * math.cos(a)
        # coarser enclosures far away, so the distance stays flat and poster-like
        lod = np.where(Y > 760, 5.2, np.where(Y > 400, 2.3, 1.0))
        U0, V0 = U, V
        U, V = U / lod, V / (lod * np.where(lod > 1, 1.35, 1))
        V = V + 9 * np.sin(U / 71.0) + 5 * np.sin(U / 23.0 + 2)
        row = np.floor(V / rh)
        fv = V - row * rh
        off = hash01(row, row * 3 + 1, self.seed) * cw
        U2 = U + off + 7 * np.sin(V / 37.0 + row)
        col = np.floor(U2 / cw)
        cut = .32 + .36 * hash01(row, col, self.seed + 7)
        fu = U2 / cw - col
        half = fu > cut
        cell = col * 2 + half
        du = np.minimum(np.minimum(np.abs(fu - cut), fu), 1 - fu) * cw
        dv = np.minimum(fv, rh - fv)
        edge = np.minimum(du, dv)
        pal = [(96, 152, 72), (120, 168, 72), (72, 128, 64), (152, 184, 80), (216, 192, 96), (88, 144, 64),
               (184, 192, 88), (232, 200, 112), (64, 120, 64), (136, 168, 72), (168, 128, 72), (112, 160, 72)]
        h = hash01(row, cell, self.seed + 3)
        i = (h * len(pal)).astype(int)
        img = np.array(pal, float)[i]
        # drilled/mown lines on some fields, along alternating axes
        st = hash01(row, cell, self.seed + 11)
        along = np.where(hash01(row, cell, self.seed + 12) > .5, U, V)
        line = (np.floor(along / 5.0) % 2 == 0) & (st > .45) & (Y < 330)
        img[line] *= .93
        far = np.clip((Y - 260) / 1000, 0, 1)[..., None] ** .8
        img = np.where(far > .97, np.array([136, 168, 136]), img)
        img = img * (1 - far) + np.array([136, 168, 136]) * far
        # hedges: a dark line with a cast shadow on the side away from the sun
        wid = hedge * (1 + .35 * np.sin(U * .9) * np.sin(V * .7)) + np.minimum(Y, 400) * .0016
        sh = (np.minimum(np.where(fu > cut, fu - cut, fu), 9) * cw < wid * 2.0) | (fv < wid * 1.7)
        hd = edge < wid * .62
        hc = np.array([32, 80, 56.]); hf = np.array([120, 156, 130.])
        img = np.where(sh[..., None], img * .80, img)
        img = np.where(hd[..., None], hc * (1 - far) + hf * far, img)
        self.U, self.V, self.edge, self.wid, self.Y, self.X = U, V, edge, wid, Y, X
        self.cv.masked(g, np.clip(img, 0, 248))

    def tree(self, X, Y, r, tones=((24, 64, 48), (48, 104, 56), (112, 152, 64))):
        sx, sy = self.proj(X, Y)
        k = self.f / Y * r
        c = self.cv
        c.ellipse(sx + k * .9, sy, k * 1.35, k * .36, (40, 72, 48))
        c.ellipse(sx, sy - k * .85, k, k * .95, tones[0])
        c.ellipse(sx - k * .14, sy - k * 1.0, k * .80, k * .74, tones[1])
        c.ellipse(sx - k * .32, sy - k * 1.22, k * .42, k * .36, tones[2])

    def hedge_trees(self, n, seed, xr, yr, avoid=None, r=(3.2, 5.6)):
        q = rng(seed)
        pts = []
        s = self.cv.ss
        while len(pts) < n:
            Y = 1 / q.uniform(1 / yr[1], 1 / yr[0]); X = q.uniform(*xr) * Y
            sx, sy = self.proj(X, Y)
            i, j = int(sy * s), int(sx * s)
            if not (0 <= i < self.edge.shape[0] and 0 <= j < self.edge.shape[1]):
                continue
            if self.edge[i, j] > self.wid[i, j] or (avoid and avoid(X, Y)):
                continue
            pts.append((X, Y, q.uniform(*r)))
        for X, Y, rr in sorted(pts, key=lambda p: -p[1]):
            self.tree(X, Y, rr)

    # ------------------------------------------------------------ airfield, in runway axes (along, across)
    def set_airfield(self, X0, Y0, heading):
        a = math.radians(heading)
        self.af = (X0, Y0, math.sin(a), math.cos(a))

    def a2g(self, al, ac, z=0.0):
        X0, Y0, s, c = self.af
        return (X0 + al * s + ac * c, Y0 + al * c - ac * s, z)

    def g2a(self, X, Y):
        X0, Y0, s, c = self.af
        return (X - X0) * s + (Y - Y0) * c, (X - X0) * c - (Y - Y0) * s

    def apoly(self, pts, c):
        self.gpoly([self.a2g(*p) for p in pts], c)

    def arect(self, a0, a1, c0, c1, col, n=12):
        L = np.linspace(a0, a1, n)
        self.apoly([(a, c0) for a in L] + [(a, c1) for a in L[::-1]], col)

    def runway(self, length, width, tones=((120, 128, 128), (136, 144, 144)), marks=True):
        self.arect(-8, length + 8, -width * .5 - 1.4, width * .5 + 1.4, (184, 184, 144))
        self.arect(0, length, -width / 2, width / 2, tones[0])
        self.arect(0, length, -width / 2, width * .02, tones[1])
        w = (248, 248, 232)
        if marks:
            for k in range(6):
                x = -width / 2 + width * (.09 + k * .15)
                self.arect(3, 17, x, x + width * .075, w, 2)
            a = 36
            while a < length - 8:
                self.arect(a, a + 11, -width * .03, width * .03, w, 2)
                a += 21

    def hangar(self, al, ac, L, W, H, body=((160, 168, 152), (112, 128, 120)), roof=((104, 136, 112), (56, 88, 80)), door=(48, 72, 72), n=14):
        """Curved-roof shed: long axis along the runway, door on the near gable."""
        t = np.linspace(0, math.pi, n)
        prof = [(ac + W / 2 - W / 2 * math.cos(q), H * .55 + H * .45 * math.sin(q)) for q in t]
        self.apoly([(al, ac + W, 0), (al + L, ac + W, 0), (al + L * 1.0, ac + W + H * 1.4, 0), (al, ac + W + H * 1.4, 0)], (72, 112, 64))
        for i in range(n - 1):
            (c0, z0), (c1, z1) = prof[i], prof[i + 1]
            c = mix(roof[0], roof[1], np.clip((i / (n - 2)) * 1.5 - .15, 0, 1) > .5) if False else (roof[0] if i < n * .52 else roof[1])
            self.apoly([(al, c0, z0), (al + L, c0, z0), (al + L, c1, z1), (al, c1, z1)], c)
        self.apoly([(al, ac, 0), (al + L, ac, 0), (al + L, ac, H * .55), (al, ac, H * .55)], body[0])
        self.apoly([(al, ac, 0)] + [(al, c, z) for c, z in prof] + [(al, ac + W, 0)], body[1])
        self.apoly([(al - .1, ac + W * .14, 0), (al - .1, ac + W * .14, H * .62), (al - .1, ac + W * .86, H * .62), (al - .1, ac + W * .86, 0)], door)
        self.apoly([(al - .2, ac + W * .47, 0), (al - .2, ac + W * .47, H * .62), (al - .2, ac + W * .53, H * .62), (al - .2, ac + W * .53, 0)], body[1])

    def box(self, al, ac, L, W, z0, z1, front, side, top):
        self.apoly([(al, ac, z1), (al + L, ac, z1), (al + L, ac + W, z1), (al, ac + W, z1)], top)
        self.apoly([(al, ac, z0), (al + L, ac, z0), (al + L, ac, z1), (al, ac, z1)], side)
        self.apoly([(al, ac, z0), (al, ac + W, z0), (al, ac + W, z1), (al, ac, z1)], front)

    def windsock(self, al, ac, h=11, n=5):
        x, y0 = self.proj(*self.a2g(al, ac)); _, y1 = self.proj(*self.a2g(al, ac, h))
        w = (y0 - y1) * .07
        self.cv.rect(x - w, y1, x + w, y0, (240, 240, 224))
        L = (y0 - y1) * 1.05 / n
        for i in range(n):
            a, b = (y0 - y1) * (.17 - .02 * i), (y0 - y1) * (.17 - .02 * (i + 1))
            d = lambda k: y1 + a + k * L * .16
            self.cv.poly([(x + i * L, d(i) - a), (x + (i + 1) * L, d(i + 1) - b), (x + (i + 1) * L, d(i + 1) + b), (x + i * L, d(i) + a)],
                         (240, 104, 32) if i % 2 == 0 else (248, 240, 216))

    def ground_glyph(self, g, al, ac, L, W, col):
        """Paint a pixel glyph flat on the ground, read from the near end."""
        h, w = g.shape
        for j in range(h):
            for i in range(w):
                if g[j, i]:
                    a = al + (h - 1 - j) * L / h
                    c = ac + i * W / w
                    self.arect(a, a + L / h * 1.03, c, c + W / w * 1.03, col, 2)

    def tower(self, al, ac, s=1.0):
        w = (240, 232, 208); w2 = (200, 192, 176)
        self.box(al, ac, 9 * s, 12 * s, 0, 8 * s, w2, w, (224, 216, 192))
        self.box(al + 1.5 * s, ac + 2 * s, 6 * s, 8 * s, 8 * s, 13 * s, (56, 104, 128), (120, 176, 192), (184, 56, 40))
        self.box(al + 1 * s, ac + 1.4 * s, 7 * s, 9.2 * s, 13 * s, 14.4 * s, (152, 40, 32), (208, 56, 40), (224, 88, 56))
        self.apoly([(al - .1, ac + 3 * s, 2 * s), (al - .1, ac + 9 * s, 2 * s), (al - .1, ac + 9 * s, 5 * s), (al - .1, ac + 3 * s, 5 * s)], (72, 104, 112))

    def parked(self, al, ac, s=1.0, col=(248, 248, 232), accent=(208, 48, 32)):
        """Little plan-view aeroplane on the grass."""
        self.arect(al - 3.6 * s, al + 3.4 * s, ac + 1.6 * s, ac + 2.6 * s, (72, 112, 56), 2)
        self.arect(al - 4 * s, al + 3 * s, ac - .55 * s, ac + .55 * s, col, 2)
        self.arect(al + .2 * s, al + 1.9 * s, ac - 5 * s, ac + 5 * s, col, 2)
        self.arect(al - 4 * s, al - 2.9 * s, ac - 1.8 * s, ac + 1.8 * s, accent, 2)
