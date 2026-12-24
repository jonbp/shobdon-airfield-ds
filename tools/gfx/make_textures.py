"""World textures: 4bpp (max 16 colours). Index 0 is transparent on the billboards and digits."""
import math

import numpy as np

from gfxlib import C, Canvas, MAGENTA, bayer, rng, save_indexed, snap


def save(idx, pal, name):
    assert len(pal) <= 16 and idx.max() < len(pal), name
    save_indexed(idx, [MAGENTA if c == MAGENTA else tuple(int(v) for v in snap(c)) for c in pal], name)


def grid(w, h):
    y, x = np.mgrid[0:h, 0:w]
    return x, y


def wrap_noise(w, h, cells, seed):
    """Tileable value noise, 0..1."""
    q = rng(seed).random((cells, cells))
    x, y = grid(w, h)
    fx, fy = x / w * cells, y / h * cells
    x0, y0 = np.floor(fx).astype(int), np.floor(fy).astype(int)
    tx, ty = fx - x0, fy - y0
    tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
    g = lambda a, b: q[b % cells, a % cells]
    return ((g(x0, y0) * (1 - tx) + g(x0 + 1, y0) * tx) * (1 - ty) + (g(x0, y0 + 1) * (1 - tx) + g(x0 + 1, y0 + 1) * tx) * ty)


# ---------------------------------------------------------------- foliage
LEAF = [MAGENTA, (16, 32, 32), (24, 56, 40), (32, 80, 48), (56, 112, 56), (88, 144, 64), (136, 176, 80), (184, 208, 112),
        (48, 32, 32), (88, 64, 48), (128, 96, 64)]


def foliage(w, h, blobs, seed, trunk=None, ragged=1.1, light=(-.55, -.75)):
    """Clumps of leaves: every blob is a little shaded sphere, broken up by leaf-sized noise."""
    q = rng(seed)
    x, y = grid(w, h)
    a = np.zeros((h, w), int)
    n = q.random((h, w))
    leaf = (np.sin(x * 2.1 + np.sin(y * 1.7) * 1.6) + np.sin(y * 2.3 + x * .9)) * .5       # -1..1, 2-3px clumps
    if trunk:
        cx, y0, wd = trunk
        for yy in range(y0, h):
            t = (yy - y0) / max(h - y0, 1)
            k = wd / 2 + (1.2 * t ** 4 if t > .6 else 0)
            for xx in range(w):
                u = xx + .5 - cx
                if abs(u) < k:
                    a[yy, xx] = 10 if u < -k * .3 else (9 if u < k * .35 else 8)
    for bx, by, rx, ry in blobs:
        dx, dy = (x + .5 - bx) / rx, (y + .5 - by) / ry
        d = np.hypot(dx, dy) + (leaf * .10 + (n - .5) * .10) * ragged
        z = np.sqrt(np.clip(1 - np.minimum(d, 1) ** 2, 0, 1))
        lit = dx * light[0] + dy * light[1] + z * .35
        v = 3.55 + lit * 2.7 + leaf * .75 + (n - .5) * .5
        m = d < 1
        a[m] = np.clip(np.round(v), 2, 7)[m]
        rim = m & (d > .80) & (dy > .25)
        a[rim] = np.minimum(a[rim], 2)
    # dark under-edge so the silhouette sits on any background
    op = (a > 0) & (a < 8)
    below = np.zeros_like(op); below[:-1] = ~op[1:]; below[-1] = True
    right = np.zeros_like(op); right[:, :-1] = ~op[:, 1:]; right[:, -1] = True
    a[op & below] = 1
    a[op & right & ~below] = np.minimum(a[op & right & ~below], 2)
    return a.astype(np.uint8)


def trees():
    a = foliage(32, 32, [(16, 17, 9, 7), (8.5, 17.5, 7.2, 6), (23.8, 17.6, 7.2, 6.2), (16, 20.5, 8, 4.6), (10.5, 10.5, 7.2, 6.4),
                         (21.5, 11, 7.4, 6.4), (15.5, 6.6, 7, 6), (15, 13, 6.4, 5.4)], 3, trunk=(16, 22, 3.6))
    save(a, LEAF, "tex_tree_broad.png")
    # conifer: stacked skirts
    pal = [MAGENTA, (8, 24, 32), (16, 48, 40), (24, 64, 48), (40, 88, 56), (64, 112, 64), (104, 144, 80), (144, 176, 104), (48, 32, 32), (88, 64, 48), (128, 96, 64)]
    q = rng(8)
    a = np.zeros((32, 32), np.uint8)
    a[27:32, 15:17] = [[10, 8]] * 5
    a[31, 14:18] = [10, 9, 8, 8]
    for y0, y1, w0, w1 in ((20, 29, 3, 11.0), (14, 23.4, 2.4, 9.2), (8, 17.4, 1.6, 7.2), (3, 11.4, .9, 5.0), (0, 5.4, .4, 2.8)):
        for yy in range(int(y0), int(math.ceil(y1))):
            t = (yy - y0) / (y1 - y0)
            hw = w0 + (w1 - w0) * t ** .85
            for xx in range(32):
                u = xx + .5 - 16
                jag = (xx * 5 + int(y0)) % 3 * .9 * t
                if abs(u) <= hw and yy < y1 - jag + 1 - .16 * (abs(u) / hw) * 0:
                    v = 4.6 - u / hw * 1.9 - t * .9 + (q.random() - .5) * 1.5
                    if t > .78:
                        v -= 1.4
                    if t < .18 and y0 > 0:
                        v = 1.6
                    a[yy, xx] = int(np.clip(round(v), 1, 7))
    save(a, pal, "tex_tree_conifer.png")
    b = foliage(32, 16, [(7, 10, 6.4, 5.4), (25, 10, 6.4, 5.4), (16, 8.4, 8, 6.8), (11, 7.6, 5.4, 5), (21, 7.4, 5.2, 4.8), (16, 12, 13.5, 3.8)], 21)
    b[15][b[15] == 0] = 0
    save(b, LEAF[:8], "tex_bush.png")


# ---------------------------------------------------------------- buildings
def window(a, x, y, w, h, frame, glass, glint, sill, dark, bars=True):
    a[y:y + h, x:x + w] = frame
    a[y + 1:y + h - 1, x + 1:x + w - 1] = glass
    for j in range(1, h - 1):                                   # diagonal reflection
        for i in range(1, w - 1):
            if (i + j) in (3, 4):
                a[y + j, x + i] = glint
    if bars:
        a[y + 1:y + h - 1, x + w // 2] = frame
        a[y + h // 2, x + 1:x + w - 1] = frame
    a[y + h, x - 1:x + w + 1] = sill
    a[y, x:x + w] = dark


def brick():
    pal = [(48, 24, 24), (104, 48, 40), (144, 64, 48), (168, 80, 56), (192, 104, 72), (128, 88, 72), (240, 232, 208), (40, 72, 96),
           (112, 160, 184), (200, 192, 168), (24, 72, 56), (40, 104, 72), (232, 192, 96), (88, 72, 64)]
    q = rng(4)
    a = np.zeros((32, 32), np.uint8)
    for r in range(16):                                         # 2px courses, 4px bricks, running bond
        for c in range(-1, 9):
            t = q.choice([1, 2, 3, 4], p=[.06, .24, .58, .12])
            for i in range(4):
                xx = c * 4 + i + (2 if r % 2 else 0)
                if 0 <= xx < 32:
                    a[r * 2, xx] = t if i < 3 else 2
                    a[r * 2 + 1, xx] = 2 if t > 1 else 1
    window(a, 3, 5, 8, 9, 6, 7, 8, 9, 13)
    window(a, 21, 5, 8, 9, 6, 7, 8, 9, 13)
    a[3:5, 2:12] = 4; a[3:5, 20:30] = 4; a[3:5, [4, 7, 10, 22, 25, 28]] = 1      # soldier-course lintels
    a[13:32, 12:20] = 6; a[12, 12:20] = 13
    a[14:32, 13:19] = 10
    a[15:19, 14:18] = 8; a[16:19, 14:18] = 7; a[21:30, 14:18] = 11; a[22:30, 15:18] = 10
    a[23, 18] = 12; a[22, 18] = 12
    a[31, 11:21] = 9
    a[30:32, 0:11] = 1; a[30:32, 21:] = 1; a[31, 11:21] = 9
    save(a, pal, "tex_house_wall.png")


def timber():
    pal = [(24, 24, 24), (48, 40, 40), (72, 64, 56), (248, 248, 232), (232, 224, 200), (208, 200, 176), (40, 64, 80), (112, 152, 168),
           (96, 56, 40), (136, 80, 48), (120, 112, 104), (152, 144, 136), (232, 184, 88)]
    q = rng(9)
    a = np.full((32, 32), 3, np.uint8)
    a[q.random((32, 32)) > .90] = 4
    def beam(x0, y0, x1, y1):                                   # inclusive box, grain in the wide ones
        a[y0:y1 + 1, x0:x1 + 1] = np.where(q.random((y1 - y0 + 1, x1 - x0 + 1)) > .82, 1, 0)
        if y1 < 28 and x1 - x0 > y1 - y0:                       # soft shadow under each rail
            r = a[y1 + 1, x0:x1 + 1]; r[r >= 3] = 5
    def brace(x0, y0, x1, y1):
        n = max(abs(x1 - x0), abs(y1 - y0))
        for i in range(n + 1):
            a[round(y0 + (y1 - y0) * i / n), round(x0 + (x1 - x0) * i / n)] = 0
    beam(0, 0, 31, 1); beam(0, 14, 31, 15); beam(0, 28, 31, 29)
    beam(0, 7, 9, 7); beam(22, 7, 31, 7); beam(0, 22, 10, 22)
    beam(0, 0, 0, 29); beam(31, 0, 31, 29)
    for x in (9, 22):
        beam(x, 0, x, 29)
    beam(5, 0, 5, 14); beam(26, 0, 26, 14); beam(5, 15, 5, 28)
    brace(1, 13, 4, 8); brace(30, 13, 27, 8)
    window(a, 11, 3, 10, 9, 1, 6, 7, 5, 0)
    a[4:11, 14] = 1; a[4:11, 17] = 1; a[7, 12:20] = 1           # leaded casement
    window(a, 23, 18, 8, 7, 1, 6, 7, 5, 0)
    a[16:30, 11:20] = 0
    a[17:30, 12:19] = 8; a[17:30, 13] = 9; a[17:30, 15] = 9; a[17:30, 17] = 9
    a[23, 18] = 12
    x, y = grid(32, 32)
    a[30:, :] = np.where((x[30:] + (y[30:] == 31) * 2) % 5 == 0, 2, np.where(q.random((2, 32)) > .5, 10, 11))
    save(a, pal, "tex_house_white.png")


def roof():
    pal = [(40, 40, 48), (64, 64, 80), (88, 88, 104), (104, 104, 120), (120, 120, 136), (144, 144, 152), (112, 96, 104), (104, 120, 96)]
    q = rng(6)
    a = np.zeros((32, 32), np.uint8)
    for r in range(8):
        off = 2 if r % 2 else 0
        for c in range(8):
            t = q.choice([2, 3, 4, 3, 6, 7], p=[.24, .30, .20, .16, .06, .04])
            for j in range(4):
                for i in range(4):
                    v = t
                    if j == 3: v = 0
                    elif i == 3: v = 1
                    elif j == 2 and t in (3, 4): v = t - 1
                    elif j == 0 and i == 0 and t in (3, 4): v = 5
                    a[r * 4 + j, (c * 4 + i + off) % 32] = v
    save(a, pal, "tex_roof.png")


def barn():
    pal = [(24, 40, 40), (48, 72, 64), (64, 96, 80), (80, 112, 96), (104, 136, 112), (136, 160, 136), (136, 80, 48), (176, 104, 56),
           (144, 136, 120), (168, 160, 144), (112, 104, 96), (16, 24, 24)]
    q = rng(14)
    x, y = grid(32, 32)
    a = np.array([5, 4, 3, 2], np.uint8)[x % 4]
    a[:, 0::4][q.random((32, 8)) > .8] = 4
    for yy in (8, 17):                                          # sheet laps with nail heads
        a[yy] = 1; a[yy + 1, 1::4] = 1
    for _ in range(9):                                          # rust weeping down the corrugations
        cx, cy, L = q.integers(0, 32), q.choice([8, 17, 0]), q.integers(3, 8)
        for k in range(L):
            if cy + 1 + k < 25:
                a[cy + 1 + k, cx] = 7 if k < L // 2 else 6
    a[0] = 0; a[1] = 1
    a[25:32] = 8                                                # concrete-block plinth
    a[25:32][q.random((7, 32)) > .7] = 9
    a[24] = 0; a[28] = 10; a[31] = 10
    for i in range(0, 32, 8):
        a[25:28, i] = 10; a[29:31, (i + 4) % 32] = 10
    save(a, pal, "tex_barn.png")


def office():
    """Two storeys of an office or shop front; repeats both ways, tinted by the game."""
    pal = [(24, 32, 40), (232, 228, 220), (208, 204, 196), (176, 172, 168), (56, 80, 96), (80, 112, 128), (136, 168, 176), (144, 140, 136)]
    q = rng(31)
    a = np.full((32, 32), 1, np.uint8)
    a[q.random((32, 32)) > .9] = 2
    for y0 in (3, 19):
        for x0 in (1, 9, 17, 25):
            a[y0:y0 + 8, x0:x0 + 6] = 4
            a[y0:y0 + 3, x0:x0 + 6] = 5
            a[y0 + 1, x0 + 1:x0 + 3] = 6
            a[y0:y0 + 8, x0 + 3] = 7
            a[y0 + 8, x0:x0 + 6] = 3
    a[14:16] = 3; a[30:32] = 3; a[15] = 7; a[31] = 7           # floor bands
    save(a, pal, "tex_office.png")


def shed():
    """Pale profiled cladding on industrial sheds."""
    pal = [(232, 236, 236), (216, 220, 224), (200, 204, 208), (176, 184, 188), (152, 160, 168), (112, 120, 128)]
    x, y = grid(32, 32)
    a = np.array([0, 1, 2, 3], np.uint8)[x % 4]
    a[10] = 4; a[21] = 4                                        # sheet laps
    a[29:32] = 5
    save(a, pal, "tex_shed.png")


def hangar():
    pal = [(16, 32, 32), (40, 56, 56), (64, 88, 80), (80, 104, 96), (96, 120, 104), (120, 144, 128), (152, 176, 152), (128, 96, 64),
           (56, 88, 104), (136, 176, 184), (200, 208, 184), (184, 64, 40), (224, 200, 120)]
    q = rng(31)
    x, y = grid(64, 32)
    a = np.array([5, 4, 3, 2], np.uint8)[x % 4]
    for yy in (13, 22):
        a[yy] = 1
    a[0] = 0; a[1] = 6; a[2] = 1
    for x0 in (4, 20, 36, 52):                                  # strip of industrial windows
        a[5:12, x0 - 1:x0 + 9] = 1
        a[5:11, x0:x0 + 8] = 8
        for j in range(6):
            for i in range(8):
                if (i + j) in (3, 4, 9): a[5 + j, x0 + i] = 9
        a[5:11, x0 + 2:x0 + 8:3] = 1; a[8, x0:x0 + 8] = 1
        a[11, x0 - 1:x0 + 9] = 6
    for _ in range(12):
        cx, cy, L = q.integers(0, 64), q.choice([13, 22]), q.integers(2, 6)
        a[cy + 1:min(cy + 1 + L, 30), cx] = 7
    a[29] = 1; a[30:] = 10; a[31] = 4; a[30, ::9] = 5
    for px in (0, 16, 32, 48):                                  # portal frame lines
        a[2:30, (px - 2) % 64] = 1
    save(a, pal, "tex_hangar_wall.png")
    # doors: four sliding leaves
    b = np.zeros((32, 64), np.uint8)
    b[:] = np.where(x % 4 == 0, 4, np.where(x % 4 == 3, 2, 3))
    b[0] = 0; b[1] = 6; b[2] = 5; b[3] = 0                      # track housing
    for k in range(4):
        x0 = k * 16
        b[4:30, x0] = 0; b[4:30, x0 + 1] = 6; b[4:30, x0 + 15] = 1
        b[4, x0 + 1:x0 + 15] = 5
        b[17, x0 + 1:x0 + 15] = 1; b[16, x0 + 1:x0 + 15] = 5
        b[7:13, x0 + 3:x0 + 14] = 1
        b[8:12, x0 + 4:x0 + 13] = 8
        for j in range(4):
            for i in range(9):
                if (i + j) in (3, 4, 9): b[8 + j, x0 + 4 + i] = 9
        b[8:12, x0 + 8] = 1
        b[21:25, x0 + (12 if k % 2 == 0 else 3)] = 12
    h = (x + y) // 3 % 2 == 0
    b[27:30] = np.where(h[27:30], 12, 0)                        # hazard kick-strip
    b[27:30, ::16] = 0
    b[30] = 0; b[31] = 10
    save(b, pal, "tex_hangar_door.png")


def tower():
    pal = [(24, 32, 40), (240, 232, 208), (224, 208, 176), (192, 176, 152), (152, 136, 120), (40, 80, 104), (72, 128, 152), (144, 192, 200),
           (208, 232, 224), (208, 48, 32), (144, 32, 32), (248, 248, 240), (72, 88, 88), (24, 80, 56), (232, 192, 96)]
    q = rng(17)
    x, y = grid(64, 32)
    a = np.full((32, 64), 1, np.uint8)
    a[q.random((32, 64)) > .93] = 2
    a[0] = 10; a[1:3] = 9; a[3] = 0                             # eaves band
    a[4:13] = 5                                                 # glazed visual control room
    for j in range(4, 13):
        t = (x[j] + (j - 4)) % 16
        a[j] = np.where(t < 3, 8, np.where(t < 6, 7, np.where(j < 8, 6, 5)))
    a[4:13, 0::8] = 11; a[4:13, 7::8] = 12
    a[13] = 11; a[14] = 0
    a[15] = 11; a[16] = 12; a[17] = np.where(x[17] % 4 == 0, 12, 1); a[18] = np.where(x[18] % 4 == 0, 12, 1)   # balcony rail
    a[19] = 11; a[20] = 4; a[21] = 3
    for x0 in (4, 18, 50):
        a[23:29, x0:x0 + 8] = 12; a[24:28, x0 + 1:x0 + 7] = 5
        for j in range(4):
            for i in range(6):
                if (i + j) in (2, 3): a[24 + j, x0 + 1 + i] = 7
        a[24:28, x0 + 4] = 11; a[29, x0 - 1:x0 + 9] = 3
    a[22:31, 34:42] = 11; a[23:31, 35:41] = 13; a[24:27, 36:40] = 6; a[24, 36:39] = 7; a[28, 39] = 14
    a[31] = 4; a[30][a[30] == 1] = 3; a[30][a[30] == 2] = 3
    save(a, pal, "tex_tower.png")


def church():
    pal = [(40, 40, 40), (96, 88, 80), (128, 120, 104), (152, 144, 120), (176, 168, 144), (200, 192, 160), (120, 128, 96), (32, 40, 64),
           (56, 88, 128), (168, 56, 48), (224, 176, 80), (80, 136, 96)]
    q = rng(23)
    a = np.zeros((32, 32), np.uint8)
    y0 = 0
    for h in (4, 5, 4, 5, 4, 5, 5):                             # random-coursed rubble
        x0 = int(q.integers(0, 5)); start = x0
        while x0 < start + 32:
            w = min(int(q.integers(4, 9)), start + 32 - x0)
            t = int(q.choice([2, 3, 4, 3, 4, 6], p=[.18, .27, .22, .15, .10, .08]))
            for j in range(h):
                for i in range(w):
                    v = 1 if (j == h - 1 or i == w - 1) else (min(t + 1, 5) if (j == 0 and t < 5) else t)
                    a[y0 + j, (x0 + i) % 32] = v
            x0 += w
        y0 += h
    cx = 16
    for yy in range(4, 27):                                     # lancet window, dressed stone surround
        for xx in range(32):
            u = abs(xx + .5 - cx)
            def inside(r, base):
                if yy > base: return False
                if yy >= 12: return u < r
                return math.hypot(u + r * .7, yy + .5 - 12) < r * 1.7
            if inside(7, 26): a[yy, xx] = 5 if (yy // 3 + (xx < 16)) % 3 else 4
            if inside(5, 24): a[yy, xx] = 0
            if inside(4, 23):
                a[yy, xx] = [8, 8, 7, 9, 8, 10, 8, 11, 7][(xx // 2 * 2 + yy // 2 * 5) % 9]
    a[6:24, 15:17] = np.where(a[6:24, 15:17] != 5, 0, 5)
    a[13, 12:20] = 0; a[19, 12:20] = 0
    a[25, 9:23] = 5; a[26, 8:24] = 5; a[27, 8:24] = 1
    save(a, pal, "tex_church.png")


# ---------------------------------------------------------------- ground
def runway():
    pal = [(72, 80, 88), (88, 96, 104), (96, 104, 112), (104, 112, 120), (112, 120, 128), (120, 128, 136), (128, 136, 136), (56, 64, 72), (112, 120, 104)]
    q = rng(41)
    n = wrap_noise(64, 64, 4, 1) * .6 + wrap_noise(64, 64, 8, 2) * .4
    v = 2.0 + (n - .5) * 3.4 + bayer(64, 64) * 1.0
    a = np.clip(np.round(v), 1, 5).astype(np.uint8)
    p = q.random((64, 64))
    a[p > .965] = 6; a[p < .03] = 0
    def crack(x, y, dx, dy, L, wob):
        for _ in range(L):                                      # tar-sealed cracks wrap at the edges
            a[int(y) % 64, int(x) % 64] = 7 if q.random() < .35 else 0
            x += dx + q.normal(0, wob); y += dy + q.normal(0, wob)
    crack(5, 20, .8, .3, 26, .55); crack(44, 50, .5, .8, 18, .55)
    w = q.random((64, 64)) > .994
    a[w] = 8
    save(a, pal, "tex_runway.png")


def grass():
    pal = [(64, 104, 48), (80, 120, 56), (88, 136, 56), (96, 144, 64), (112, 160, 72), (128, 176, 80), (152, 192, 96), (168, 168, 88)]
    q = rng(52)
    x, y = grid(64, 64)
    n = wrap_noise(64, 64, 8, 5) * .5 + wrap_noise(64, 64, 16, 6) * .5
    stripe = np.where((x // 16) % 2 == 0, 3.7, 2.3)             # mower stripes, 16px wide
    v = stripe + (n - .5) * 1.7 + (bayer(64, 64) - .5) * .9
    a = np.clip(np.round(v), 1, 5).astype(np.uint8)
    for _ in range(170):                                        # blades: short vertical dashes
        px, py = q.integers(0, 64, 2)
        t = q.random()
        a[py, px] = 6 if t > .72 else (5 if t > .4 else 0)
        a[(py + 1) % 64, px] = np.clip(int(a[(py + 1) % 64, px]) + (1 if t > .4 else -1), 0, 5)
    for _ in range(9):
        px, py = q.integers(0, 64, 2); a[py, px] = 7
    save(a, pal, "tex_grass.png")


def digits():
    """White designators: 16x32 cells, 12x28 characters, 3px strokes with chamfered corners."""
    a = np.zeros((64, 128), np.uint8)
    W, H, S = 12, 28, 3
    def cell(i, r):
        g = np.zeros((H, W), bool)
        r(g)
        y, x = (i // 8) * 32 + 2, (i % 8) * 16 + 2
        a[y:y + H, x:x + W] = g
    def cut(g, *corners):
        for c in corners:
            for k in range(2):
                n = 2 - k
                ys = k if "t" in c else H - 1 - k
                if "l" in c: g[ys, :n] = False
                else: g[ys, W - n:] = False
    mid = 12
    def seg(g, s):
        if "a" in s: g[:S] = True
        if "d" in s: g[-S:] = True
        if "g" in s: g[mid:mid + S] = True
        if "f" in s: g[:mid + S, :S] = True
        if "b" in s: g[:mid + S, -S:] = True
        if "e" in s: g[mid:, :S] = True
        if "c" in s: g[mid:, -S:] = True
    def simple(s, *c):
        def f(g): seg(g, s); cut(g, *c)
        return f
    def one(g):
        g[:, 5:8] = True; g[3:6, 3:5] = True; g[2:4, 4:6] = True; g[4:7, 2:4] = True
    def two(g):
        g[:S] = True; g[:5, :S] = True; g[:10, -S:] = True; g[-S:] = True; cut(g, "tl", "tr")
        for y in range(9, H - S):                               # long diagonal to the foot
            x = round(9 - (y - 9) * 9 / (H - S - 10)); g[y, max(x, 0):x + S + 1] = True
    def four(g):
        g[:, 7:10] = True; g[18:21] = True
        for y in range(0, 19):
            x = round(7 - y * 7 / 17); g[y, max(x, 0):x + S] = True
    def seven(g):
        g[:S] = True
        for y in range(S, H):
            x = round(9 - max(y - 6, 0) * 6 / (H - 7)); g[y, x:x + S] = True
    def arr(g):
        seg(g, "abfge"); cut(g, "tr"); g[mid + S - 1, -2:] = False; g[mid + S - 2, -1:] = False
        for y in range(mid + S, H):
            x = round(4 + (y - mid - S) * 5 / (H - mid - S - 1)); g[y, x:x + S] = True
    def cee(g):
        seg(g, "adfe"); g[:7, -S:] = True; g[-7:, -S:] = True; cut(g, "tl", "tr", "bl", "br")
    specs = [simple("abcdef", "tl", "tr", "bl", "br"), one, two, simple("abgcd", "tl", "tr", "bl", "br"), four, simple("afgcd", "br", "bl"),
             simple("afgecd", "tl", "tr", "bl", "br"), seven, simple("abcdefg", "tl", "tr", "bl", "br"), simple("abcdfg", "tl", "tr", "bl", "br"),
             simple("fed"), arr, cee]
    for i, s in enumerate(specs):
        cell(i, s)
    # notch the waist of 3 and 8, tail/hook of 5, 6, 9
    out = np.where(a > 0, 1, 0).astype(np.uint8)
    for i, side in ((3, "r"), (8, "lr")):
        y0, x0 = (i // 8) * 32 + 2, (i % 8) * 16 + 2
        if "r" in side: out[y0 + mid + 1, x0 + W - 1] = 0
        if "l" in side: out[y0 + mid + 1, x0] = 0
    y0, x0 = 2, 3 * 16 + 2
    out[y0 + S:y0 + 7, x0:x0 + S] = 1; out[y0 + H - 7:y0 + H - S, x0:x0 + S] = 1; out[y0 + mid:y0 + mid + S, x0:x0 + 4] = 0
    x0 = 5 * 16 + 2; out[y0 + H - 7:y0 + H - S, x0:x0 + S] = 1; out[y0 + mid, x0 + W - 2:x0 + W] = 0; out[y0 + mid + 1, x0 + W - 1] = 0
    x0 = 6 * 16 + 2; out[y0 + S:y0 + 7, x0 + W - S:x0 + W] = 1; out[y0 + mid, x0 + W - 2:x0 + W] = 0; out[y0 + mid + 1, x0 + W - 1] = 0
    y0, x0 = 34, 1 * 16 + 2; out[y0 + H - 7:y0 + H - S, x0:x0 + S] = 1; out[y0 + mid + S - 1, x0:x0 + 2] = 0; out[y0 + mid + S - 2, x0] = 0
    q = rng(3)                                                  # slight wear, kept off-white so it still reads
    worn = (out == 1) & (q.random(out.shape) > .90)
    out[worn] = 2
    # the background is tarmac, not transparent: numerals are tiles in the runway surface (the game recolours it for grass)
    n = q.random(out.shape)
    bg = np.select([n < .46, n < .92, n < .95, n < .98], [3, 4, 5, 6], 7)
    out = np.where(out == 0, bg, out).astype(np.uint8)
    save(out, [MAGENTA, (248, 248, 248), (216, 216, 216), (96, 104, 112), (104, 112, 120), (72, 80, 88), (128, 136, 136), (112, 120, 128)], "rwy_digits.png")


# ---------------------------------------------------------------- cloud
def cloud():
    pal = [MAGENTA, (144, 168, 192), (160, 184, 208), (176, 200, 216), (192, 208, 224), (208, 224, 232), (224, 232, 240), (240, 240, 240), (248, 248, 248)]
    x, y = grid(64, 64)
    blobs = [(25, 25, 13.5, 12.5), (39, 21, 10, 9.5), (47, 33, 11.5, 10.5), (14, 36, 11, 9.5), (32, 36, 16, 13), (55.5, 42, 7.5, 7),
             (8, 44, 7, 6), (20, 44, 12, 8), (44, 44, 12, 8), (33, 13.5, 6.5, 6)]
    a = np.zeros((64, 64), np.uint8)
    b = bayer(64, 64)
    best = np.full((64, 64), -9.0)
    e = .05 * np.sin(x * 1.25 + 2 * np.sin(y * .8)) + .05 * np.sin(y * 1.5 + x * .5)
    for bx, by, rx, ry in blobs:
        dx, dy = (x + .5 - bx) / rx, (y + .5 - by) / ry
        d = np.hypot(dx, dy) + e
        z = np.sqrt(np.clip(1 - np.minimum(d, 1) ** 2, 0, 1))
        best = np.where(d < 1, np.maximum(best, -dx * 1.5 - dy * 2.3 + z * 1.5), best)
    v = 5.7 + best * 1.0 - np.clip((y - 30) / 20, 0, 1) * 2.6 + (b - .5) * .9
    m = best > -9
    a[m] = np.clip(np.round(v), 1, 8)[m]
    base = 50.5 + .9 * np.sin(x * .55) + .8 * np.sin(x * .23 + 1)
    a[y > base] = 0
    # scattered wisps so the outline is not a hard ellipse
    op = a > 0
    nb = sum(np.roll(op, s, ax) for s, ax in ((1, 0), (-1, 0), (1, 1), (-1, 1)))
    a[op & (nb <= 1)] = 0
    save(a, pal, "tex_cloud.png")


def overcast():
    """Seamless grey swirls for the underside and the top of a solid layer; the game tints them."""
    pal = [(v, v, v) for v in range(128, 249, 8)]
    q = np.random.default_rng(31)
    f = np.hypot(*np.meshgrid(np.fft.fftfreq(64) * 64, np.fft.fftfreq(64) * 64))
    v = np.fft.ifft2(np.where((f > 0) & (f < 14), 1 / np.maximum(f, 1) ** 1.5, 0) * np.exp(2j * np.pi * q.random((64, 64)))).real
    v = (v - v.mean()) / v.std()
    save(np.clip(np.round(8.5 + v * 3.4 + (bayer(64, 64) - .5) * .8), 0, 15).astype(np.uint8), pal, "tex_overcast.png")


def build():
    trees(); brick(); timber(); roof(); barn(); hangar(); tower(); church(); runway(); grass(); digits(); cloud(); office(); shed(); overcast()


if __name__ == "__main__":
    build()
