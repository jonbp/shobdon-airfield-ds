#!/usr/bin/env python3
"""Validate everything in assets/gfx against the engine's rules. Exit status 0 = all good."""
import os
import sys

import numpy as np
from PIL import Image

D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "gfx")
M = (255, 0, 255)
GAUGES = ["asi120", "asi200", "asi400", "asi800", "alt", "vsi", "vsi6", "rpm", "n1", "g", "ai", "di", "tc"]

# name: (width, height, bits, index 0 transparent)
SPEC = {
    "icon": (32, 32, 4, True), "title_top": (256, 192, 8, False), "title_logo": (256, 64 * 11, 8, True), "title_bottom": (256, 192, 8, False), "panel": (256, 192, 8, None),
    **{f"gauge_{g}": (64, 64, 8, True) for g in GAUGES},
    **{f"cockpit_{c}": (256, 192, 8, True) for c in ("highwing", "canopy", "biplane", "glider", "warbird", "airliner", "fastjet")},
    "hangar": (48, 27 * 15, 8, True), "tex_tree_broad": (32, 32, 4, True), "tex_tree_conifer": (32, 32, 4, True), "tex_bush": (32, 16, 4, True),
    "tex_house_wall": (32, 32, 4, False), "tex_house_white": (32, 32, 4, False), "tex_roof": (32, 32, 4, False), "tex_barn": (32, 32, 4, False),
    "tex_hangar_wall": (64, 32, 4, False), "tex_hangar_door": (64, 32, 4, False), "tex_tower": (64, 32, 4, False), "tex_church": (32, 32, 4, False),
    "tex_runway": (64, 64, 4, False), "tex_grass": (64, 64, 4, False), "rwy_digits": (128, 64, 4, True), "tex_cloud": (64, 64, 4, True), "tex_office": (32, 32, 4, False), "tex_shed": (32, 32, 4, False), "tex_overcast": (64, 64, 4, False),
    "font8": (128, 48, 1, False), "font16": (128, 96, 1, False),
}

fails, count = [], 0


def ok(cond, msg):
    global count
    count += 1
    if not cond:
        fails.append(msg)


def pal_of(im):
    p = list(im.getpalette())
    p += [0] * (768 - len(p))
    return [tuple(p[i:i + 3]) for i in range(0, 768, 3)]


art = {}
for n, (w, h, bits, trans) in SPEC.items():
    f = os.path.join(D, n + ".png")
    ok(os.path.exists(f), f"{n}: missing")
    if not os.path.exists(f):
        continue
    im = Image.open(f); im.load()
    ok(im.mode == "P", f"{n}: mode {im.mode}")
    ok(im.size == (w, h), f"{n}: size {im.size}")
    ok("transparency" not in im.info, f"{n}: has a tRNS chunk")
    a, pal = np.array(im), pal_of(im)
    art[n] = (a, pal)
    top = {8: 223, 4: 15, 1: 1}[bits]
    ok(a.max() <= top, f"{n}: max index {a.max()} > {top}")
    ok(all(c == (0, 0, 0) for c in pal[top + 1:]), f"{n}: palette entries above {top} are not black")
    ok(all(v % 8 == 0 for i, c in enumerate(pal) for v in c if not (i == 0 and c == M)), f"{n}: colour not a multiple of 8")
    ok(M not in pal[1:], f"{n}: magenta outside index 0")
    if trans:
        ok(pal[0] == M, f"{n}: index 0 is not magenta")
        ok((a == 0).any() and (a > 0).any(), f"{n}: transparency not used")
    elif bits == 8:
        ok(not (a == 0).any(), f"{n}: opaque background uses index 0")
    elif bits == 4:
        ok(pal[0] != M, f"{n}: opaque texture has a magenta index 0")

if "panel" in art:
    pa, pp = art["panel"]
    y, x = np.mgrid[0:64, 0:64]
    r = np.hypot(x - 32, y - 32)
    for g in GAUGES:
        a, p = art[f"gauge_{g}"]
        ok(p == pp, f"gauge_{g}: palette differs from panel")
        ok(not a[r >= 28.5].any(), f"gauge_{g}: opaque pixels outside radius 28")
        if g not in ("ai", "di"):
            ok((a[r <= 28] > 0).all(), f"gauge_{g}: hole in the face")
    a, _ = art["gauge_ai"]
    ok(not a[(r > 18) & (r < 22.4)].any(), "gauge_ai: rim ticks intrude below radius 23")
    for j in range(2):
        for i in range(4):
            c = pa[j * 64:j * 64 + 64, i * 64:i * 64 + 64]
            ok(len(np.unique(c[r <= 28])) == 1, f"panel: gauge face {i},{j} is not plain")
    ok(len(np.unique(pa[137:187, 164:191])) == 1, "panel: readout window is not blank")

if "title_bottom" in art:
    a, p = art["title_bottom"]
    calm = np.ones(a.shape, bool)
    calm[130:168, 76:180] = False                            # the JBP logo and address
    box = np.array(p)[a[28:172, 24:232][calm[28:172, 24:232]]]
    ok(np.ptp(box, axis=0).max() <= 16 and box.max() <= 80, "title_bottom: text area is not calm and dark")

for c in ("highwing", "canopy", "biplane", "glider", "warbird", "airliner", "fastjet"):
    if f"cockpit_{c}" in art:
        a, _ = art[f"cockpit_{c}"]
        ok((a[60:130, 110:146] > 0).mean() < .13, f"cockpit_{c}: central view obstructed")
        ok((a[188:, 40:216] > 0).all(), f"cockpit_{c}: gap at the bottom edge")

for n in ("tex_runway", "tex_grass", "tex_roof"):             # seam contrast no worse than the texture's own
    if n in art:
        a, p = art[n]
        lum = np.array(p, float)[a] @ [.3, .59, .11]
        for ax in (0, 1):
            step = np.abs(np.diff(lum, axis=ax)).mean(axis=1 - ax)
            seam = np.abs(np.take(lum, 0, ax) - np.take(lum, -1, ax)).mean()
            ok(seam <= step.max() * 1.15, f"{n}: visible seam on axis {ax} ({seam:.1f} vs {step.max():.1f})")

for n, mode in (("logo", "RGBA"), ("preview", "RGB")):
    f = os.path.join(D, n + ".png")
    ok(os.path.exists(f), f"{n}: missing")
    if os.path.exists(f):
        im = Image.open(f)
        ok(im.mode == mode, f"{n}: mode {im.mode}")
        if n == "logo":
            ok(im.width == 1600, f"logo: width {im.width}")
            ok(np.array(im)[..., 3].min() == 0, "logo: no transparency")
ok(os.path.exists(os.path.join(D, "CREDITS.md")), "CREDITS.md missing")

for f in fails:
    print("FAIL", f)
print(f"check_gfx: {count - len(fails)}/{count} checks passed over {len(SPEC) + 2} images")
sys.exit(1 if fails else 0)
