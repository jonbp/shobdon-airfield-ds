"""logo.png: the full-size emblem and wordmark (RGBA, 1600 px wide).  logo_small.png: the wordmark alone, for the README."""
import numpy as np
from PIL import Image, ImageDraw

from aircraft3d import render, rot, trainer, trainer_mat
from gfxlib import C, Canvas, path
from make_title import BRIGHT
from scene import Scene
from wordmark import dilate, wordmark

W, H, OUTK, SS = 320, 206, 5, 2
DH = 132                       # scene canvas height; the arch stops behind the lettering


def build():
    k = OUTK * SS
    cv = Canvas(W, DH, k)
    s = Scene(cv, horizon=76, f=250, height=52, vx=160, field_seed=9)
    s.sky(sun=(104, 80), rays=30)
    s.cloud(238, 62, 9)
    s.cloud(82, 50, 6)
    s.hill(63, 5.0, 46, 3, (152, 184, 184), (128, 168, 176))
    s.hill(68.5, 4.6, 34, 12, (104, 144, 144), (80, 120, 136), wood=((72, 112, 112), (88, 128, 120)))
    s.hill(73.5, 3.6, 31, 21, (112, 152, 88), (80, 128, 88), wood=((40, 88, 72), (64, 112, 80)), tree=.5,
           patches=[(120, 11, 2.2, 3, (200, 192, 104)), (206, 12, 2.2, 3, (216, 200, 112))])
    s.fields()
    s.set_airfield(0, 200, 0)
    s.arect(-140, 420, -34, 34, (136, 176, 80), 40)
    for q in range(-3, 4):
        s.arect(-140, 420, max(q * 11.4 - 5.7, -34), min(q * 11.4, 34), (120, 160, 72), 40)
    s.runway(400, 22)
    s.arect(-140, 2, -11, 11, (120, 128, 128), 4); s.arect(-140, 2, -11, .3, (136, 144, 144), 4)
    s.hedge_trees(70, 4, (-.62, .62), (150, 760), avoid=lambda X, Y: abs(X) < 38, r=(3.0, 5.0))
    big = Image.new("RGBA", (W * k, H * k), (0, 0, 0, 0))
    # dome
    yy, xx = np.mgrid[0:DH * k, 0:W * k]
    yy = (yy + .5) / k; xx = (xx + .5) / k
    def dome(r):
        return (np.hypot(xx - 160, np.minimum(yy - 124, 0)) < r) & (yy < 130)
    def put(mask, col):
        big.paste(Image.new("RGBA", (W * k, DH * k), tuple(col) + (255,)), (0, 0), Image.fromarray((mask * 255).astype(np.uint8)))
    put(dome(121), C["green_dk"]); put(dome(118.4), (248, 240, 208)); put(dome(114.6), C["red"]); put(dome(112.4), C["green_dk"])
    big.paste(cv.im, (0, 0), Image.fromarray((dome(111) * 255).astype(np.uint8)))
    # aircraft banking towards us, wings breaking the rim
    a = Canvas(W, H, k)
    rgb, mask, info = render(trainer(), trainer_mat, rot(222, 8, 13), W * k, H * k, 25.5 * k, 164 * k, 72 * k,
                          dist=24, sun=(-.5, -.6, .7), levels=(.12, .46, .84), tones=BRIGHT)
    m = Image.fromarray((mask * 255).astype(np.uint8))
    out = dilate(m, 1.3 * k)
    big.paste(Image.new("RGBA", big.size, C["ink"] + (255,)), (0, 0), out)
    big.paste(Image.fromarray(np.dstack([rgb.astype(np.uint8), np.full(mask.shape, 255, np.uint8)]), "RGBA"), (0, 0), m)
    # propeller disc
    R = rot(222, 8, 13)
    def ring(r):
        t = np.linspace(0, 2 * np.pi, 160)
        P = np.stack([np.full_like(t, 2.46), r * np.cos(t), .02 + r * np.sin(t)], 1) @ R.T
        q = 24 / (24 + P[:, 1])
        return [tuple(v) for v in np.stack([164 * k + P[:, 0] * 25.5 * k * q, 72 * k - P[:, 2] * 25.5 * k * q], 1)]
    ov = Image.new("RGBA", big.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    d.polygon(ring(1.04), fill=(248, 248, 232, 150)); d.polygon(ring(.99), fill=(248, 248, 232, 62))
    d.polygon(ring(.62), fill=(248, 248, 232, 84)); d.polygon(ring(.56), fill=(248, 248, 232, 50))
    hub = np.zeros(mask.shape, bool)
    hub[mask] = info["part"][mask] == info["names"].index("spin")
    ov.paste((0, 0, 0, 0), (0, 0), Image.fromarray((hub * 255).astype(np.uint8)))
    big = Image.alpha_composite(big, ov)
    wordmark(big, 12, 120, 294, k, outline=2.2, drop=3.4, ds_gap=5, solid=True)
    im = big.resize((W * OUTK, H * OUTK), Image.BOX)
    im.save(path("logo.png"))
    small()


def small():
    """The name as the title scenes show it (see logo() in make_title.py), but sharp."""
    k = 16
    im = Image.new("RGBA", (136 * k, 48 * k), (0, 0, 0, 0))
    wordmark(im, 4, 4, 128, k, outline=1.1, drop=1.6, ds_gap=2.5, solid=True)
    im = im.crop(im.getbbox())
    im.resize((im.width // 2, im.height // 2), Image.BOX).save(path("logo_small.png"), optimize=True)


if __name__ == "__main__":
    build()
