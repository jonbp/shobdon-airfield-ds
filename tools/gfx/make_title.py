"""title_top.png and title_bottom.png."""
import numpy as np
from PIL import Image

from aircraft3d import TONES, render, rot, trainer, trainer_mat
from make_fonts import FONT16
from gfxlib import C, Canvas, bayer, index_image, snap
from scene import Scene
from wordmark import wordmark


def landscape(cv, **kw):
    s = Scene(cv, **kw)
    s.sky()
    s.cloud(214, 80, 8.5)
    s.cloud(150, 86, 5)
    s.hill(81, 5.0, 46, 3, (152, 184, 184), (128, 168, 176))
    s.hill(86.5, 4.6, 34, 8, (104, 144, 144), (80, 120, 136), wood=((72, 112, 112), (88, 128, 120)))
    s.hill(91.5, 3.6, 31, 15, (112, 152, 88), (80, 128, 88), wood=((40, 88, 72), (64, 112, 80)), tree=.5,
           patches=[(36, 11, 2.2, 3, (200, 192, 104)), (92, 9, 2.4, 3, (144, 176, 88)), (176, 12, 2.2, 3, (216, 200, 112)), (232, 9, 2.0, 3, (136, 168, 80))])
    return s


def airfield(s):
    s.set_airfield(26, 156, 13)
    s.fields()
    inside = lambda X, Y, m=0: -26 - m < s.g2a(X, Y)[0] < 400 + m and -46 - m < s.g2a(X, Y)[1] < 72 + m
    s.arect(-26, 390, -44, 70, (136, 176, 80), 40)
    for k in range(-3, 5):                                   # mown stripes
        s.arect(-26, 390, k * 14.6 - 7, min(k * 14.6, 70), (120, 160, 72), 40)
    s.arect(14, 230, 27, 34, (160, 168, 152), 20)            # taxiway and apron
    s.arect(14, 22, 8, 34, (160, 168, 152), 4)
    s.arect(150, 157, 8, 34, (160, 168, 152), 4)
    s.arect(72, 180, 34, 40, (160, 168, 152), 12)
    s.runway(360, 19)
    for g, c in (("2", -5.6), ("6", .8)):
        s.ground_glyph(FONT16[g], 21, c, 13, 4.8, (248, 248, 232))
    s.hedge_trees(120, 4, (-.62, .62), (112, 760), avoid=lambda X, Y: inside(X, Y, 5))
    s.hangar(196, 41, 40, 30, 18)
    s.hangar(140, 41, 40, 30, 18, roof=((136, 160, 120), (88, 120, 96)), body=((192, 200, 176), (136, 152, 136)))
    s.hangar(88, 41, 36, 30, 18, roof=((208, 104, 64), (152, 56, 40)), body=((224, 200, 160), (184, 152, 120)), door=(64, 56, 56))
    s.tower(58, 40, 1.15)
    for a, c in ((6, 45), (20, 58), (34, 47)):
        s.parked(a, c, 1.35)
    s.windsock(26, -24, 12)


def aircraft(cv, yaw, pitch, roll, scale, cx, cy, **kw):
    ss = cv.ss
    rgb, mask, info = render(trainer(), trainer_mat, rot(yaw, pitch, roll), cv.w * ss, cv.h * ss, scale * ss, cx * ss, cy * ss, **kw)
    return rgb, mask, info


# brighter shadow side than the default: at this size the fuselage must stay clearly red and cream
BRIGHT = dict(TONES, red=[(152, 32, 32), (192, 40, 32), (216, 56, 32), (240, 112, 56)],
              cream=[(160, 160, 160), (216, 200, 168), (240, 224, 184), (248, 248, 224)],
              green=[(16, 56, 48), (24, 72, 56), (32, 96, 64), (88, 144, 88)])


def build_top():
    cv = Canvas(256, 192, 6)
    s = landscape(cv)
    airfield(s)
    rgb, mask, _ = aircraft(cv, 33, 14, -20, 12.5, 76, 130, sun=(-.42, -.62, .72), levels=(.12, .46, .84), tones=BRIGHT)
    # soft-edged shadow on the fields, displaced away from the sun
    from PIL import Image as I
    sh = np.zeros_like(mask)
    small = np.asarray(I.fromarray((mask * 255).astype(np.uint8)).resize((mask.shape[1] // 3, mask.shape[0] // 6)))
    oy, ox = 176 * 6 - small.shape[0] // 2 - 20, 150 * 6 - small.shape[1] // 2 + 60
    H, W = min(small.shape[0], sh.shape[0] - oy), min(small.shape[1], sh.shape[1] - ox)
    sh[oy:oy + H, ox:ox + W] = small[:H, :W] > 127
    a = np.asarray(cv.im)[..., :3].astype(float)
    cv.masked(sh, a * .72)
    # keyline then aircraft
    m = Image.fromarray((mask * 255).astype(np.uint8))
    from wordmark import dilate
    cv.masked(np.asarray(dilate(m, 5)) > 0, (24, 40, 48))
    cv.masked(mask, rgb)
    # propeller arc
    wordmark(cv.im, 22, 9, 212, 6, outline=1.5, drop=2.4, ds_gap=4)
    out, _ = cv.down()
    index_image(out, "title_top.png")


def wings(cv, cx, cy, s, c1, c2, c3):
    """Deco pilot's-wings badge."""
    for sgn in (1, -1):
        for i, (l, w) in enumerate(((30, 2.6), (25, 2.6), (19, 2.6))):
            y = cy + (i - 1) * 3.4 * s
            x0, x1 = cx + sgn * 6 * s, cx + sgn * l * s
            cv.poly([(x0, y - w / 2 * s), (x1, y - w / 2 * s), (x1 - sgn * 2.8 * s, y + w / 2 * s), (x0, y + w / 2 * s)], c1 if i != 1 else c2)
    cv.ellipse(cx, cy, 8.2 * s, 8.2 * s, c3)
    cv.ellipse(cx, cy, 7 * s, 7 * s, c1)
    cv.ellipse(cx, cy, 5.8 * s, 5.8 * s, c3)
    # tiny aeroplane, seen from above
    cv.rect(cx - .8 * s, cy - 4.2 * s, cx + .8 * s, cy + 4 * s, c1)
    cv.rect(cx - 4.6 * s, cy - 1.9 * s, cx + 4.6 * s, cy - .1 * s, c1)
    cv.rect(cx - 2 * s, cy + 2.7 * s, cx + 2 * s, cy + 4 * s, c1)


def build_bottom():
    W, H, ss = 256, 192, 6
    cv = Canvas(W, H, ss, (16, 48, 56))
    x, y = cv.grid()
    # dusk sky with quiet rays, seen above and beside the menu board
    ang = np.arctan2(150 - y, x - 128)
    ray = np.floor(ang / np.pi * 30) % 2 == 0
    base = np.where((y < 60)[..., None], (24, 56, 72), (32, 72, 80)).astype(float)
    base[(y >= 60) & (y < 110)] = (24, 64, 80)
    base[(y >= 110) & (y < 140)] = (40, 80, 80)
    base[(y >= 140)] = (56, 88, 80)
    base[ray] *= .90
    cv.masked(np.ones(x.shape, bool), base)
    s = Scene(cv, horizon=160, f=230, height=34)
    s.hill(140, 7, 40, 3, (32, 72, 72), (24, 56, 64))
    s.hill(150, 5, 30, 9, (24, 64, 56), (16, 48, 48), tree=.8)
    s.fields(cw=60, rh=34)
    img = np.asarray(cv.im)[..., :3].astype(float)
    night = img * np.array([.34, .46, .52]) + np.array([4, 10, 14])
    cv.masked(y > 160, night)
    s.set_airfield(0, 200, 0)
    # runway lights running in from both bottom corners
    for sx in (-1, 1):
        for t in np.linspace(0, 1, 7):
            px, py = 128 + sx * (118 - 96 * t ** .8), 188 - 12 * t
            r = 1.0 - .45 * t
            cv.ellipse(px, py, r * 1.9, r * 1.5, (112, 104, 64))
            cv.ellipse(px, py, r, r * .85, (248, 224, 144))
    # the board: chamfered, stepped deco corners
    def board(i, c):
        x0, y0, x1, y1 = 14 + i, 18 + i, 242 - i, 179 - i
        k = 7
        cv.poly([(x0 + k, y0), (x1 - k, y0), (x1 - k, y0 + k), (x1, y0 + k), (x1, y1 - k), (x1 - k, y1 - k), (x1 - k, y1),
                 (x0 + k, y1), (x0 + k, y1 - k), (x0, y1 - k), (x0, y0 + k), (x0 + k, y0 + k)], c)
    board(-3, (8, 32, 32))
    board(-1, (184, 144, 80))
    board(0, (16, 48, 40))
    board(2, (72, 88, 64))
    board(3, (16, 40, 40))
    for cx0 in (20, 236):
        for cy0 in (24, 173):
            cv.rect(cx0 - 2, cy0 - 2, cx0 + 2, cy0 + 2, (184, 56, 40))
    cv.rect(128 - 36, 8, 128 + 36, 25, (16, 40, 40))
    cv.poly([(92, 8), (164, 8), (170, 17), (164, 26), (92, 26), (86, 17)], (184, 144, 80))
    cv.poly([(92.6, 9), (163.4, 9), (168.8, 17), (163.4, 25), (92.6, 25), (87.2, 17)], (24, 72, 56))
    wings(cv, 128, 17, 1.0, (240, 224, 176), (216, 176, 104), (152, 40, 32))
    out, _ = cv.down()
    index_image(out, "title_bottom.png")


def build():
    build_top()
    build_bottom()


if __name__ == "__main__":
    build()
