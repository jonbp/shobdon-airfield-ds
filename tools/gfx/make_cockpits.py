"""Cockpit overlays, 256x192, index 0 transparent. Drawn in vector, resolved to hard outer edges."""
import math

import numpy as np

from gfxlib import C, Canvas, bez, index_image, mirror, rng, smooth

LEATHER = [(16, 16, 24), (24, 32, 40), (40, 48, 56), (64, 72, 80), (96, 104, 112)]
PANEL = [(8, 24, 24), (24, 48, 40), (32, 64, 56), (48, 88, 72), (72, 112, 88)]


def both(cv, pts, c, w=256):
    cv.poly(pts, c); cv.poly(mirror(pts, w), c)


def bar(cv, pts, w, tones, w2=None, side=-1, sym=True):
    """Rounded strut: dark edge, body, and a highlight on one side. tones = dark, mid, light."""
    w2 = w if w2 is None else w2
    for m in ((False, True) if sym else (False,)):
        p = mirror(pts) if m else pts
        cv.stroke(p, w, tones[0], w2)
        cv.stroke(p, w - 2.5, tones[1], w2 - 2.5)      # 1.25px edge: the outermost pixel is always dark
        q = np.asarray(p, float)
        d = np.gradient(q, axis=0) if len(q) > 2 else np.repeat((q[1] - q[0])[None], 2, 0)
        n = np.stack([-d[:, 1], d[:, 0]], 1); n /= np.hypot(n[:, 0], n[:, 1])[:, None]
        if n[0, 0] > 0:
            n = -n                                            # light always from the upper left
        cv.stroke([tuple(v) for v in q + n * ((w - 2.5) * .24)], max((w - 2.5) * .42, .9), tones[2], max((w2 - 2.5) * .42, .9))


def below(curve, y=193):
    return list(curve) + [(curve[-1][0], y), (curve[0][0], y)]


def shift(pts, dy, dx=0):
    return [(x + dx, y + dy) for x, y in pts]


def coaming(cv, top, panel_y=178, roll=5.0):
    """Padded leather glare shield over a strip of the green panel seen on the lower screen."""
    cv.poly(below(shift(top, -1.0)), LEATHER[0])
    cv.poly(below(top), LEATHER[3])
    cv.poly(below(shift(top, 1.5)), LEATHER[2])
    cv.poly(below(shift(top, roll)), LEATHER[1])
    hi = [p for p in top if 34 < p[0] < 150]
    if len(hi) > 2:
        cv.stroke(shift(hi, 1.0), 1.1, LEATHER[4])
    if panel_y:
        cv.rect(0, panel_y - 2, 256, 193, LEATHER[0])
        cv.rect(0, panel_y, 256, 193, PANEL[2])
        cv.rect(0, panel_y, 256, panel_y + 2.5, PANEL[1])
        cv.rect(0, 190, 256, 193, PANEL[1])
        for x in range(14, 256, 38):
            cv.ellipse(x + .5, panel_y + 7.5, 2.4, 2.4, PANEL[0]); cv.ellipse(x + .3, panel_y + 7.2, 1.8, 1.8, (144, 152, 144))
            cv.rect(x - 1.2, panel_y + 6.8, x + 1.8, panel_y + 7.7, (48, 56, 56))


def stitches(cv, top, dy, step=5.0, col=(120, 120, 112)):
    p = np.asarray(top, float)
    xs = np.arange(p[0, 0] + 3, p[-1, 0] - 2, step)
    for x in xs:
        y = np.interp(x, p[:, 0], p[:, 1]) + dy
        cv.rect(x, y, x + 2, y + 1, col)


def finish(cv, name):
    rgb, al = cv.down()
    mask = al >= .5
    index_image(rgb, name, mask=mask, n=160)


def nose(cv, top, tones):
    """Cowling hump: concentric bands get darker down its flanks. tones = light..dark."""
    cv.poly(below(shift(top, -1.0)), tones[-1])
    c = np.asarray(top, float)
    cx = c[:, 0].mean()
    order = [(1.0, tones[2]), (.80, tones[1]), (.50, tones[0])]
    for k, col in order:
        q = [(cx + (x - cx) * k, y) for x, y in top]
        cv.poly(below(q), col)


# ----------------------------------------------------------------
def highwing():
    cv = Canvas(256, 192, 8)
    cream = [(248, 240, 208), (232, 216, 176), (192, 176, 152), (72, 72, 80)]
    hump = smooth([(50, 170), (60, 156), (82, 147), (106, 143), (128, 142), (150, 143), (174, 147), (196, 156), (206, 170)])
    nose(cv, hump, cream)
    cv.poly([(118, 141.6), (138, 141.6), (146, 172), (110, 172)], C["red"])
    cv.poly([(118, 141.6), (121, 141.6), (114.6, 172), (110, 172)], (152, 32, 32))
    for sx in (1, -1):                                        # cowl hatch and fasteners
        e = 128 + sx * 34
        cv.stroke([(128 + sx * 25, 143), (e, 160)], .9, (144, 136, 128))
        for t in (.25, .65):
            cv.ellipse(128 + sx * (28.5 + 9 * t), 143.8 + 17 * t, 1, .8, (112, 112, 112))
    # wing roots across the top corners, seen from below
    under = [(-2, -2), (92, -2), (70, 6), (40, 15), (14, 29), (-2, 40)]
    both(cv, shift(under, 2.2), (40, 48, 56))
    both(cv, under, (208, 192, 160))
    both(cv, [(-2, -2), (92, -2), (70, 6), (54, 10.5), (38, 7), (16, 14), (-2, 24)], (240, 224, 184))
    both(cv, [(-2, 17), (18, 8), (42, -2), (47, -2), (22, 9.6), (-2, 20.5)], C["red"])
    for sx in (0, 1):
        q = lambda x: 256 - x if sx else x
        cv.ellipse(q(33), 11.5, 4.4, 3.0, (72, 80, 88)); cv.ellipse(q(33), 11.8, 3.2, 2.0, (24, 32, 40))   # cabin air vent
        for x, y in ((6, 30), (16, 24), (27, 18.5), (52, 8.8), (64, 5)):
            cv.ellipse(q(x), y, .8, .8, (136, 128, 120))
    cv.rect(60, -1, 196, 4.4, (40, 48, 56)); cv.rect(60, -1, 196, 3.2, (208, 192, 160)); cv.rect(60, -1, 196, 1.4, (240, 224, 184))
    # door posts
    post = bez((21, 170), (17, 110), (4, 28), n=24)
    bar(cv, post, 11, [(40, 48, 56), (200, 184, 152), (248, 232, 192)], 8.5)
    bar(cv, bez((27.5, 168), (22.5, 110), (9, 28), n=24), 2.6, [(24, 24, 32), (40, 48, 56), (64, 72, 80)], 2.4)     # door seal
    top = smooth([(-4, 168), (18, 161), (56, 155), (96, 152.5), (128, 152), (160, 152.5), (200, 155), (238, 161), (260, 168)])
    coaming(cv, top)
    stitches(cv, top, 7.5)
    finish(cv, "cockpit_highwing.png")


def canopy():
    cv = Canvas(256, 192, 8)
    grey = [(232, 232, 224), (200, 208, 208), (152, 160, 168), (56, 64, 72)]
    hump = smooth([(72, 176), (78, 160), (94, 149), (110, 144.5), (128, 143), (146, 144.5), (162, 149), (178, 160), (184, 176)])
    nose(cv, hump, grey)
    cv.poly([(117, 143.2), (139, 143.2), (150, 176), (106, 176)], (32, 40, 48))          # anti-glare panel
    cv.poly([(117, 143.2), (128, 142.6), (128, 176), (106, 176)], (48, 56, 64))
    both(cv, [(94, 148), (103, 145.2), (92, 176), (80, 176)], C["red"])                   # trainer flash
    both(cv, [(103, 145.2), (105, 144.9), (95, 176), (92, 176)], (248, 248, 240))
    alloy = [(32, 40, 48), (112, 128, 128), (192, 200, 192)]
    # fixed windscreen frames, then the nearer canopy arch
    bar(cv, smooth([(57, 172), (52, 128), (54, 84), (64, 40), (84, -4)]), 5.2, alloy, 4.8)
    bar(cv, smooth([(13, 186), (6.4, 130), (6.4, 84), (19, 38), (49, -5)]), 8.6, [(24, 32, 40), (88, 104, 104), (168, 176, 168)], 7.0)
    for sx in (0, 1):
        for x, y in ((10.3, 164), (7.2, 140), (5.8, 116), (6.0, 92), (9.6, 66), (18, 42), (32, 17)):
            cv.ellipse(256 - x if sx else x, y, 1.0, 1.0, (32, 40, 48))
    # canopy rails
    both(cv, [(-2, 172), (14, 174), (44, 178), (44, 193), (-2, 193)], (32, 40, 48))
    both(cv, [(-2, 173.4), (14, 175.4), (44, 179.4), (44, 182), (14, 178), (-2, 176)], (152, 160, 160))
    top = smooth([(26, 194), (34, 181), (54, 170), (84, 162), (108, 158.5), (128, 157.5), (148, 158.5), (172, 162), (202, 170), (222, 181), (230, 194)])
    coaming(cv, top, panel_y=None)
    pan = smooth([(46, 194), (58, 184), (88, 177.5), (128, 175.5), (168, 177.5), (198, 184), (210, 194)])
    cv.poly(below(shift(pan, -1.6)), LEATHER[0]); cv.poly(below(pan), PANEL[1]); cv.poly(below(shift(pan, 2.4)), PANEL[2])
    stitches(cv, [p for p in top if 50 < p[0] < 206], 8)
    for x in (70, 96, 160, 186):
        cv.ellipse(x, 187.4 - (3 if 90 < x < 170 else 0), 2.2, 2.2, PANEL[0]); cv.ellipse(x - .2, 187.1 - (3 if 90 < x < 170 else 0), 1.6, 1.6, (144, 152, 144))
    # standby compass bowl let into the coaming
    cv.ellipse(128, 167.5, 11, 6.2, LEATHER[0]); cv.ellipse(128, 167.1, 9.6, 5.0, (72, 80, 88)); cv.ellipse(128, 167.5, 8.4, 4.1, (16, 24, 32))
    for i, x in enumerate(range(121, 136, 2)):
        cv.rect(x, 165.6 if i % 2 else 164.4, x + .9, 168, (248, 232, 184))
    cv.rect(127.6, 164, 128.6, 171, (240, 120, 40))
    finish(cv, "cockpit_canopy.png")


def biplane():
    cv = Canvas(256, 192, 8)
    red, redd, redl = (208, 48, 32), (144, 32, 32), (240, 96, 56)
    cream, creamd = (248, 240, 208), (208, 192, 160)
    # lower wings in the bottom corners
    lw = [(-2, 158), (30, 161), (70, 168), (70, 193), (-2, 193)]
    both(cv, shift(lw, -1.2), (64, 24, 32)); both(cv, lw, red)
    both(cv, [(-2, 158), (30, 161), (70, 168), (70, 170), (30, 163.4), (-2, 160.4)], redl)
    for a, b in (((-2, 164), (-2, 171)), ((8, 193), (24, 193)), ((40, 193), (52, 193))):
        both(cv, [(74, 172), a, b], cream)
    # flying wires and interplane struts
    for p, q in (((60, 172), (10, 18)), ((56, 172), (6, 20)), ((14, 162), (70, 16))):
        for m in (0, 1):
            f = (lambda v: (256 - v[0], v[1])) if m else (lambda v: v)
            cv.stroke([f(p), f(q)], 1.15, (88, 96, 104))
    bar(cv, [(13, 163), (8, 14)], 6.2, [(56, 24, 32), cream, (248, 248, 240)], 5.8)
    # upper wing: underside, trailing edge towards us, with the centre-section cut-out
    te = [(-2, 19), (40, 18), (78, 16.8), (92, 15), (103, 9.5), (113, 6.4), (128, 5.6)]
    te = te + mirror(te[:-1])[::-1]
    te = smooth(te, 8)
    wing = lambda dy: [(-2, -2)] + shift(te, dy) + [(258, -2)]
    cv.poly(wing(1.4), (56, 16, 24)); cv.poly(wing(0), redd)
    cv.poly(wing(-3.2), red)
    for x in range(8, 256, 20):                                # rib tapes
        yy = np.interp(x, [p[0] for p in te], [p[1] for p in te]) - 3.2
        cv.stroke([(x + (128 - x) * .04, yy), (x + (128 - x) * .10, -2)], 1.0, redd)
    for a, b in ((20, 36), (52, 66)):
        both(cv, [(a, -2), (b, -2), (b - 5, 15.0), (a - 6, 15.4)], creamd)
    # cowling with a sunburst
    hump = smooth([(62, 180), (66, 164), (80, 151), (102, 143.6), (128, 141), (154, 143.6), (176, 151), (190, 164), (194, 180)])
    nose(cv, hump, [red, red, redd, (56, 16, 24)])
    hm = cv.shape_mask(lambda t: t.poly(below(hump), (1, 1, 1)))
    x, y = cv.grid()
    ang = np.degrees(np.arctan2(200 - y, x - 128))
    ray = (np.floor((ang + 9) / 18) % 2 == 0) & hm
    a = np.asarray(cv.im)[..., 0] < 180
    cv.masked(ray, cream); cv.masked(ray & a, creamd)
    cv.stroke(shift(hump, .4), 1.0, (56, 16, 24)); cv.stroke([p for p in shift(hump, 1.5) if 78 < p[0] < 150], 1.0, (248, 248, 232))
    cabin = [(56, 24, 32), cream, (248, 248, 240)]
    bar(cv, [(81, 166), (73, 13)], 5.8, cabin, 5.4)
    bar(cv, [(100, 150), (93, 12)], 4.8, cabin, 4.6)
    # little wrap-round windscreen
    ws = smooth([(60, 178), (68, 156), (82, 139), (100, 133), (128, 131.5), (156, 133), (174, 139), (188, 156), (196, 178)])
    cv.stroke(ws, 2.3, (32, 40, 48)); cv.stroke(shift(ws, -.3), 1.1, (200, 216, 216))
    # leather cockpit rim
    top = smooth([(20, 196), (34, 183), (58, 173), (90, 165.5), (128, 163), (166, 165.5), (198, 173), (222, 183), (236, 196)])
    coaming(cv, top, panel_y=None)
    pan = smooth([(56, 194), (70, 185), (98, 180), (128, 178.6), (158, 180), (186, 185), (200, 194)])
    cv.poly(below(shift(pan, -1.6)), LEATHER[0]); cv.poly(below(pan), PANEL[1]); cv.poly(below(shift(pan, 2.2)), PANEL[2])
    stitches(cv, [p for p in top if 40 < p[0] < 216], 8.5, col=(176, 128, 80))
    finish(cv, "cockpit_biplane.png")


def glider():
    cv = Canvas(256, 192, 8)
    white = [(248, 248, 248), (224, 232, 232), (184, 200, 208), (88, 104, 120)]
    # canopy rail sweeping round the nose
    sill = smooth([(-4, 160), (18, 170), (52, 177.5), (90, 180.5), (128, 181.5), (166, 180.5), (204, 177.5), (238, 170), (260, 160)])
    n = smooth([(76, 192), (92, 178), (110, 172), (128, 170), (146, 172), (164, 178), (180, 192)])
    nose(cv, n, white)
    cv.poly(below(shift(sill, -1)), white[3]); cv.poly(below(sill), white[0]); cv.poly(below(shift(sill, 2.2)), white[1])
    cv.poly(below(shift(sill, 5)), white[2]); cv.poly(below(shift(sill, 6.4)), (40, 48, 56)); cv.poly(below(shift(sill, 8.2)), (64, 72, 80))
    # instrument binnacle
    pod = smooth([(84, 196), (87, 185), (97, 179), (128, 176.5), (159, 179), (169, 185), (172, 196)])
    cv.poly(below(shift(pod, -1.2)), LEATHER[0]); cv.poly(below(pod), LEATHER[3]); cv.poly(below(shift(pod, 1.8)), LEATHER[2])
    for cx, col in ((105, (168, 184, 176)), (128, (168, 184, 176)), (151, (168, 184, 176))):
        cv.ellipse(cx, 193, 9.6, 9.6, (16, 16, 24)); cv.ellipse(cx, 193, 8.6, 8.6, col); cv.ellipse(cx, 193, 7.4, 7.4, (16, 24, 32))
        for t in range(-60, 61, 30):
            r = math.radians(t)
            cv.stroke([(cx + 5 * math.sin(r), 193 - 5 * math.cos(r)), (cx + 7 * math.sin(r), 193 - 7 * math.cos(r))], 1.0, (240, 240, 232))
    cv.stroke([(128, 193), (124, 187)], 1.2, C["orange"]); cv.stroke([(105, 193), (99.6, 191)], 1.2, C["orange"])
    # yaw string: taped at the base, a slightly lazy length of red wool
    cv.rect(127, 153, 129, 170, (216, 40, 32)); cv.rect(128, 142, 130, 153, (216, 40, 32)); cv.rect(128, 139, 129, 142, (216, 40, 32))
    cv.rect(125, 168, 131, 171, (248, 248, 248)); cv.rect(125, 171, 131, 172, (136, 152, 160))
    # clear-vision panel on the left, and glints in the perspex
    fr, fr2 = (216, 232, 240), (136, 160, 176)
    cv.rect(5, 112, 34, 113, fr); cv.rect(5, 143, 34, 144, fr); cv.rect(4, 113, 5, 143, fr); cv.rect(34, 113, 35, 143, fr)
    cv.rect(5, 113, 34, 114, fr2); cv.rect(19, 114, 20, 143, fr2); cv.rect(22, 126, 23, 131, fr)
    gl = (232, 240, 248)
    cv.stroke(bez((8, 62), (15, 32), (40, 10), n=20), 1.3, gl, 1.05)
    cv.stroke(bez((15, 58), (20, 40), (31, 28), n=20), 1.1, gl, 1.05)
    cv.stroke(bez((249, 48), (244, 30), (230, 17), n=16), 1.2, gl, 1.05)
    finish(cv, "cockpit_glider.png")


def warbird():
    cv = Canvas(256, 192, 8)
    grn, brn = (72, 96, 56), (120, 96, 64)
    x, y = cv.grid()
    camo = (np.sin(x * .055 + 1.3 + .9 * np.sin(y * .10)) + np.sin(y * .13 + x * .025)) > .15
    # wings: broad elliptical planform falling away each side
    wl = smooth([(-4, 153), (20, 157), (48, 165), (74, 176), (90, 193)])
    for m in (0, 1):
        w = mirror(wl) if m else wl
        cv.poly(below(shift(w, -1.2)), (32, 40, 32))
        msk = cv.shape_mask(lambda t: t.poly(below(w), (1, 1, 1)))
        cv.masked(msk, grn); cv.masked(msk & camo, brn)
        cv.stroke(shift([p for p in w if 0 < p[0] < 256], 1), 1.0, (152, 152, 112))
    # the long nose
    hump = smooth([(64, 193), (72, 172), (84, 158), (98, 148), (112, 142.8), (128, 141.4), (144, 142.8), (158, 148), (172, 158), (184, 172), (192, 193)])
    cv.poly(below(shift(hump, -1.1)), (24, 32, 24))
    hm = cv.shape_mask(lambda t: t.poly(below(hump), (1, 1, 1)))
    cam2 = (np.sin(x * .062 + .55 + .9 * np.sin(y * .17)) + .5 * np.sin(y * .21 - x * .04)) > .15
    cv.masked(hm, (88, 112, 64)); cv.masked(hm & cam2, (144, 112, 72))
    side = np.abs(x - 128) - 1.05 * np.maximum(y - 146, 0) ** .92
    shade = hm & (side > 1)
    a = np.asarray(cv.im)[..., :3].astype(float)
    cv.masked(shade, a * .72)
    cv.stroke([p for p in shift(hump, .9) if 100 < p[0] < 150], 1.1, (184, 176, 128))
    both(cv, [(121, 141.8), (122, 141.8), (112, 176), (110.6, 176)], (48, 56, 40))            # cowl hinge lines
    for m in (0, 1):                                          # ejector exhausts
        for i in range(4):
            px, py = 94.5 - i * 5.2, 153.4 + i * 5.0
            q = (lambda v: 256 - v) if m else (lambda v: v)
            cv.stroke([(q(px + 2.4), py + 1.4), (q(px - 3.6), py - .4)], 3.4, (24, 24, 24), 3.0, cap="round")
            cv.stroke([(q(px + 1.6), py + .5), (q(px - 3.2), py - 1.0)], 1.2, (152, 104, 72))
    # framed windscreen
    fr = [(24, 32, 32), (72, 96, 80), (136, 160, 128)]
    bar(cv, [(26, 188), (50, -4)], 8.2, fr, 7.2)
    bar(cv, [(74, 176), (92, 10)], 6.4, fr, 5.8)
    cv.poly([(86, -2), (170, -2), (167, 12), (89, 12)], fr[0]); cv.poly([(88, -2), (168, -2), (166, 10.6), (90, 10.6)], fr[1]); cv.rect(92, 8.2, 164, 9.6, fr[2])
    both(cv, [(48, -2), (92, -2), (92, 9), (50, 3)], fr[0]); both(cv, [(48, -2), (90, -2), (90, 7.4), (51, 1.6)], fr[1])
    for sx in (0, 1):
        q = lambda v: 256 - v if sx else v
        for t in np.linspace(.06, .94, 8):
            cv.ellipse(q(74 + 18 * t), 176 - 166 * t, .95, .95, fr[0])
        for t in np.linspace(.08, .95, 8):
            cv.ellipse(q(26 + 24 * t), 188 - 192 * t, 1.1, 1.1, fr[0])
    for xx in range(98, 162, 10):
        cv.ellipse(xx + .5, 4.5, 1.1, 1.1, fr[0])
    # coaming
    top = smooth([(16, 196), (30, 184), (58, 174), (92, 167.4), (128, 165), (164, 167.4), (198, 174), (226, 184), (240, 196)])
    coaming(cv, top, panel_y=None)
    pan = smooth([(50, 194), (66, 186), (96, 181), (128, 179.6), (160, 181), (190, 186), (206, 194)])
    cv.poly(below(shift(pan, -1.6)), LEATHER[0]); cv.poly(below(pan), (32, 40, 40)); cv.poly(below(shift(pan, 2.2)), (48, 56, 56))
    # reflector sight: bracket, lamp housing, thin-edged glass and an amber reticle on the view centre
    cv.poly([(112, 172), (144, 172), (141, 156), (115, 156)], (16, 16, 24)); cv.poly([(114, 171), (142, 171), (139.4, 157), (116.6, 157)], (56, 64, 72))
    cv.poly([(114, 171), (120, 171), (121, 157), (116.6, 157)], (104, 112, 120))
    cv.ellipse(128, 156, 12.5, 4.0, (16, 16, 24)); cv.ellipse(128, 155.6, 11, 2.9, (96, 104, 112)); cv.ellipse(128, 155.6, 8.4, 1.9, (240, 176, 72))
    for m in (0, 1):
        q = (lambda v: 256 - v) if m else (lambda v: v)
        cv.stroke([(q(113), 160), (q(104.6), 140)], 2.6, (24, 32, 32), 2.2)
    g = 1.15
    edge = (176, 208, 192)
    pts = [(104, 138), (104, 82)] + bez((104, 82), (104, 73), (113, 73), n=8) + bez((143, 73), (152, 73), (152, 82), n=8) + [(152, 138)]
    for p, q in zip(pts, pts[1:]):
        cv.stroke([p, q], g, edge, cap="round")
    cv.stroke([(103.4, 138.5), (152.6, 138.5)], 1.3, (72, 88, 88))
    finish(cv, "cockpit_warbird.png")


def airliner():
    """The captain's seat: big windows, posts well apart, a deep glare shield with the autopilot panel in it."""
    cv = Canvas(256, 192, 8)
    trim = [(40, 44, 52), (120, 128, 136), (176, 184, 188)]
    # overhead panel along the top edge, with rows of switches
    top = smooth([(-4, 15), (40, 9), (100, 5.5), (170, 5.5), (226, 9), (260, 15)])
    cv.poly([(-4, -4)] + shift(top, 1.4) + [(260, -4)], (24, 28, 36))
    cv.poly([(-4, -4)] + top + [(260, -4)], (104, 112, 120))
    cv.poly([(-4, -4)] + shift(top, -3.0) + [(260, -4)], (72, 80, 88))
    # window posts: beside us, in the middle (we sit on the left), and beyond the other seat
    def post(a, b, w, w2):
        cv.stroke([a, b], w + 2.4, trim[0], w2 + 2.4)
        cv.stroke([a, b], w, trim[1], w2)
        cv.stroke([(a[0] - w * .25, a[1]), (b[0] - w2 * .25, b[1])], w * .34, trim[2], w2 * .34)
    post((-1, 176), (17, -4), 13, 10)
    post((214, 172), (201, -4), 9.5, 7.5)
    post((262, 170), (246, -4), 9, 8)
    for x, y in ((3.2, 140), (7.2, 100), (11.2, 60), (212, 140), (209, 100), (206, 60)):
        cv.ellipse(x, y, 1.0, 1.0, trim[0])
    # wiper, parked
    cv.stroke([(196, 150), (118, 147.5)], 2.6, (24, 28, 32), 2.0); cv.stroke([(172, 150.4), (92, 151)], 1.6, (56, 60, 68))
    shield = smooth([(-4, 166), (20, 158), (52, 153.5), (100, 151.5), (160, 151.5), (208, 153.5), (238, 158), (260, 166)])
    coaming(cv, shield, panel_y=181, roll=6.0)
    # autopilot panel: windows without figures, knobs and lit keys
    cv.poly([(48, 178), (208, 178), (205, 162), (51, 162)], (16, 20, 28)); cv.poly([(49.5, 177), (206.5, 177), (203.8, 163), (52.2, 163)], (72, 80, 88))
    cv.rect(52.4, 163, 203.6, 164.2, (120, 128, 136))
    for x in (62, 98, 134, 170):
        cv.rect(x, 165, x + 20, 170.4, (8, 12, 16))
        for k in range(3):
            cv.rect(x + 3 + k * 5.4, 167.4, x + 6 + k * 5.4, 168.4, (232, 160, 56))
        cv.ellipse(x + 26, 170, 3.5, 3.5, (16, 20, 28)); cv.ellipse(x + 25.7, 169.6, 2.6, 2.6, (152, 160, 164)); cv.rect(x + 25.2, 167.2, x + 26.2, 169.8, (240, 240, 232))
        for k, c in enumerate(((104, 184, 96), (48, 56, 64), (48, 56, 64))):
            cv.rect(x + k * 7, 172.4, x + 5 + k * 7, 175.4, (16, 20, 28)); cv.rect(x + .6 + k * 7, 173, x + 4.4 + k * 7, 174.8, c if (x // 36 + k) % 2 else (48, 56, 64))
    for x, c in ((26, (216, 56, 40)), (226, (240, 168, 48))):          # master warning and caution
        cv.rect(x - 6, 166, x + 6, 173, (16, 20, 28)); cv.rect(x - 5, 167, x + 5, 172, tuple(v * .55 for v in c)); cv.rect(x - 5, 167, x + 5, 168.4, c)
    finish(cv, "cockpit_airliner.png")


def fastjet():
    """A one-piece windscreen, the bow of the canopy, and the glass of the head-up display (source/scene.c draws what it shows)."""
    cv = Canvas(256, 192, 8)
    alloy = [(28, 32, 40), (84, 92, 100), (144, 152, 160)]
    bar(cv, smooth([(-3, 176), (3, 120), (17, 66), (44, 26), (86, -5)]), 10.5, alloy, 8.5)
    for sx in (0, 1):
        q = lambda v: 256 - v if sx else v
        for x, y in ((0.8, 146), (5.5, 110), (13.5, 78), (27, 49), (47, 23)):
            cv.ellipse(q(x), y, 1.0, 1.0, alloy[0])
        cv.poly([(q(44), 41), (q(66), 32), (q(70), 40), (q(49), 50)], (20, 24, 32)); cv.poly([(q(46), 42), (q(65), 34), (q(68), 39.4), (q(50), 48)], (112, 152, 176))      # mirrors
        cv.poly([(q(46), 42), (q(65), 34), (q(65.8), 36), (q(47), 44)], (168, 200, 216))
    top = smooth([(-4, 184), (24, 172), (60, 163), (94, 158.5), (128, 157.5), (162, 158.5), (196, 163), (232, 172), (260, 184)])
    coaming(cv, top, panel_y=None)
    pan = smooth([(20, 194), (44, 185), (88, 180), (128, 178.6), (168, 180), (212, 185), (236, 194)])
    cv.poly(below(shift(pan, -1.6)), LEATHER[0]); cv.poly(below(pan), (48, 54, 62)); cv.poly(below(shift(pan, 2.4)), (64, 72, 80))
    for x0, x1 in ((52, 92), (108, 148), (164, 204)):          # tops of the three screens
        y = 187 if x0 == 108 else 188.5
        cv.rect(x0, y, x1, 193, (16, 20, 24)); cv.rect(x0 + 2, y + 2, x1 - 2, 193, (24, 64, 56))
    # projector housing and the glass
    cv.poly([(84, 176), (172, 176), (166, 150), (90, 150)], (12, 14, 20)); cv.poly([(86, 175), (170, 175), (164.6, 151), (91.4, 151)], (44, 50, 58))
    cv.poly([(86, 175), (96, 175), (99.5, 151), (91.4, 151)], (76, 84, 92))
    cv.ellipse(128, 152, 30, 4.4, (12, 14, 20)); cv.ellipse(128, 151.6, 27, 3.0, (32, 72, 56))
    cv.rect(98, 162, 158, 172, (12, 14, 20)); cv.rect(99, 163, 157, 171, (20, 40, 36))
    for k in range(6):
        cv.rect(102 + k * 9, 165, 108 + k * 9, 169, (72, 80, 88)); cv.rect(102 + k * 9, 165, 108 + k * 9, 166, (120, 128, 136))
    for m in (0, 1):
        q = (lambda v: 256 - v) if m else (lambda v: v)
        cv.stroke([(q(92), 158), (q(79), 122)], 3.6, (20, 24, 32), 2.6); cv.stroke([(q(91.4), 157), (q(78.6), 122)], 1.4, (92, 100, 108), 1.0)
    edge = (152, 200, 176)
    pts = [(78, 142), (78, 56)] + bez((78, 56), (78, 46), (89, 46), n=8) + bez((167, 46), (178, 46), (178, 56), n=8) + [(178, 142)]
    for p, r in zip(pts, pts[1:]):
        cv.stroke([p, r], 1.15, edge, cap="round")
    cv.stroke([(77.4, 142.5), (178.6, 142.5)], 1.3, (64, 80, 76))
    finish(cv, "cockpit_fastjet.png")


def add_reticle():
    """Pixel-exact amber reticle centred on pixel (128, 96), added after resolving the vector art."""
    from PIL import Image
    from gfxlib import path, save_indexed
    im = Image.open(path("cockpit_warbird.png"))
    a = np.array(im); pal = np.array(im.getpalette()[:768]).reshape(-1, 3)
    n = int(a.max()) + 1
    assert n <= 222
    pal = [tuple(int(v) for v in c) for c in pal[:n]] + [(248, 152, 40), (184, 88, 24)]
    y, x = np.mgrid[0:192, 0:256]
    d = np.hypot(x - 128, y - 96)
    ang = np.degrees(np.arctan2(y - 96, x - 128)) % 360
    free = a == 0
    a[free & (np.abs(d - 15) < .5) & ((ang + 11) % 45 < 34)] = n
    a[96, 128] = n
    a[96, 118:124] = n; a[96, 133:139] = n
    a[102:107, 128] = n
    save_indexed(a, pal, "cockpit_warbird.png")


def build():
    highwing(); canopy(); biplane(); glider(); warbird(); add_reticle(); airliner(); fastjet()


if __name__ == "__main__":
    build()
