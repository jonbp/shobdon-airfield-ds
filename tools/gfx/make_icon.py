"""icon.png: 32x32 ROM icon, 16 colours, hand-placed pixels."""
import numpy as np

from gfxlib import C, MAGENTA, save_indexed

PAL = [MAGENTA, C["ink"], (248, 240, 208), (216, 192, 144), C["red"], (144, 24, 32), (48, 104, 144), (152, 208, 224),
       (112, 120, 128), C["green_dk"], (88, 168, 208), (168, 216, 216), (248, 216, 128), (48, 112, 64), (120, 168, 72), (72, 80, 88)]
KEY = dict(K=1, W=2, w=3, R=4, r=5, G=6, g=7, D=8, E=9, T=15)

# Left half of a head-on high-wing aeroplane; mirrored for the right.
HALF = """
..........KKKK
KKKKKKKKKKKWWW
KRRRWWWWWWWWWW
KRRRwwwwwwwwww
.KKKKKKKKKKGGG
....KwK..KGGgg
.....KwK.KWWWW
......KwKWWWWW
.......KwWWWWR
........KWKKRR
........KRKKRr
........KKRRRr
.......KTTKEEE
.......KTTKKKT
........KK..KT
.............K
""".split()


def build():
    a = np.zeros((32, 32), np.uint8)
    y, x = np.mgrid[0:32, 0:32]
    def rr(i, r):                                   # rounded square inset by i
        dx = np.maximum(np.abs(x - 15.5) - (15.5 - i - r), 0); dy = np.maximum(np.abs(y - 15.5) - (15.5 - i - r), 0)
        return np.hypot(dx, dy) <= r + .3
    a[rr(0, 6)] = 9
    a[rr(1, 5)] = 2
    inner = rr(2, 4)
    sky = np.where(y < 9, 10, np.where(y < 15, 11, 12))
    a[inner] = sky[inner]
    ridge = 18.6 - 2.2 * np.sin(x * .33 + 1.1) - 1.0 * np.sin(x * .7)
    a[inner & (y >= ridge)] = 13
    a[inner & (y >= 21)] = 14
    a[inner & (y >= 21) & ((x + (y - 21) * np.sign(x - 15.5) * -1.6).astype(int) // 4 % 2 == 0)] = 13
    half = .9 + (y - 20) * .62
    a[inner & (y >= 21) & (np.abs(x - 15.5) < half)] = 8
    a[inner & (y >= 21) & (np.abs(np.abs(x - 15.5) - half + .2) < .55)] = 2
    a[inner & (y >= 24) & (np.abs(x - 15.5) < 1) & (y % 3 != 2)] = 2
    for j, row in enumerate(HALF):
        for i, ch in enumerate(row):
            if ch != ".":
                a[5 + j, 2 + i] = a[5 + j, 29 - i] = KEY[ch]
    save_indexed(a, PAL, "icon.png")


if __name__ == "__main__":
    build()
