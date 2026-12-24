"""hangar.png: a small picture of every flyable aircraft, rendered from the very models the game flies."""
import math
import os
import sys

import numpy as np

from gfxlib import ROOT, index_image

sys.path.insert(0, os.path.join(ROOT, "tools", "assets"))
import models  # noqa: E402

W, H, SS = 48, 27, 6
EDGE = (8, 16, 24)


def aircraft():
    """In the order of the table in source/aircraft_data.c."""
    return [models.c42(), models.c152(), models.pa28(), models.ask21(), models.chipmunk(), models.pitts(), models.spitfire(False),
            models.citation(False), models.bae146(False), models.a320(False), models.jumbo(False), models.typhoon(False), models.twinstar(True), models.mustang(False), models.mosquito(False)]


def picture(m, yaw=0.72, pitch=0.42):
    """Three-quarter view from the front, filling the frame: rgb and coverage at final size."""
    yaw = math.pi - yaw                                      # the nose (-z) comes towards us, to the left
    cy, sy, cp, sp = math.cos(yaw), math.sin(yaw), math.cos(pitch), math.sin(pitch)
    r = np.array((cy, 0, sy)); b = np.array((-sy * cp, sp, cy * cp)); u = np.cross(b, r)
    sun = np.array((-.35, .85, -.4)); sun = sun / np.linalg.norm(sun)
    P = np.array([v for p, _, _ in m.faces for v in p])
    X, Y = P @ r, P @ u
    w, h = (W - 3) * SS, (H - 3) * SS
    sc = min(w / np.ptp(X), h / np.ptp(Y))
    ox, oy = W * SS / 2 - (X.max() + X.min()) / 2 * sc, H * SS / 2 + (Y.max() + Y.min()) / 2 * sc
    img, zb = np.zeros((H * SS, W * SS, 3)), np.full((H * SS, W * SS), 1e9)
    for p, n, c in m.faces:
        if n @ b <= 0:
            continue
        col = np.array([(c >> s & 31) * 8 for s in (0, 5, 10)], float) * (0.62 + 0.45 * max(0.0, float(n @ sun)))
        q = [(ox + v @ r * sc, oy - v @ u * sc, -(v @ b)) for v in p]
        for t in ((0, 1, 2), (0, 2, 3))[:len(p) - 2]:
            (ax, ay, az), (bx, by, bz), (cx, cy_, cz) = (q[i] for i in t)
            d = (by - cy_) * (ax - cx) + (cx - bx) * (ay - cy_)
            if abs(d) < 1e-9:
                continue
            x0, x1 = max(0, int(min(ax, bx, cx))), min(W * SS - 1, int(max(ax, bx, cx)) + 1)
            y0, y1 = max(0, int(min(ay, by, cy_))), min(H * SS - 1, int(max(ay, by, cy_)) + 1)
            gy, gx = np.mgrid[y0:y1 + 1, x0:x1 + 1] + .5
            k0 = ((by - cy_) * (gx - cx) + (cx - bx) * (gy - cy_)) / d
            k1 = ((cy_ - ay) * (gx - cx) + (ax - cx) * (gy - cy_)) / d
            k2 = 1 - k0 - k1
            z = k0 * az + k1 * bz + k2 * cz
            old = zb[y0:y1 + 1, x0:x1 + 1]
            ok = (k0 >= 0) & (k1 >= 0) & (k2 >= 0) & (z < old)
            old[ok] = z[ok]
            img[y0:y1 + 1, x0:x1 + 1][ok] = col.clip(0, 255)
    cov = (zb < 1e8).reshape(H, SS, W, SS).mean((1, 3))
    rgb = img.reshape(H, SS, W, SS, 3).sum((1, 3)) / np.maximum(cov * SS * SS, 1e-9)[..., None]
    return rgb, cov


def build():
    out, mask = [], []
    for m in aircraft():
        rgb, cov = picture(m)
        solid = cov >= .35
        near = np.zeros_like(solid)                          # a dark outline, so that white wings stand out on any ground
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            near |= np.roll(np.roll(solid, dy, 0), dx, 1)
        soft = np.clip(cov * 1.25, 0, 1)[..., None]
        rgb = rgb * soft + np.array(EDGE) * (1 - soft)
        rgb[~solid] = EDGE
        out.append(rgb); mask.append(solid | near)
    index_image(np.vstack(out), "hangar.png", mask=np.vstack(mask), n=200)


if __name__ == "__main__":
    build()
