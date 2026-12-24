#!/usr/bin/env python3
"""Assemble terrarium tiles into a world-aligned height grid (32 m posts) -> data/build/dem32.npy"""
import os

import numpy as np
from PIL import Image

import geo

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
Z = 12
STEP = 32


def main():
    pad = 200
    x0, y0, x1, y1 = geo.tile_range(Z, -geo.HALF - pad, -geo.HALF - pad, geo.HALF + pad, geo.HALF + pad)
    W, H = (x1 - x0 + 1) * 256, (y1 - y0 + 1) * 256
    big = np.zeros((H, W), np.float32)
    for ty in range(y0, y1 + 1):
        for tx in range(x0, x1 + 1):
            a = np.asarray(Image.open(f"{ROOT}/data/cache/dem/{Z}_{tx}_{ty}.png").convert("RGB")).astype(np.float32)
            big[(ty - y0) * 256:(ty - y0 + 1) * 256, (tx - x0) * 256:(tx - x0 + 1) * 256] = \
                a[..., 0] * 256 + a[..., 1] + a[..., 2] / 256 - 32768
    ox, oz = geo.tile_origin(Z, x0, y0)
    s = geo.tile_size(Z) / 256
    n = 2 * geo.HALF // STEP + 1
    c = -geo.HALF + np.arange(n) * STEP
    fx, fz = (c - ox) / s - 0.5, (c - oz) / s - 0.5
    ix, iz = np.floor(fx).astype(int), np.floor(fz).astype(int)
    tx, tz = (fx - ix)[None, :].astype(np.float32), (fz - iz)[:, None].astype(np.float32)
    a, b = big[iz][:, ix], big[iz][:, ix + 1]
    d, e = big[iz + 1][:, ix], big[iz + 1][:, ix + 1]
    h = (a * (1 - tx) + b * tx) * (1 - tz) + (d * (1 - tx) + e * tx) * tz
    h = np.maximum(h, 0)
    os.makedirs(ROOT + "/data/build", exist_ok=True)
    np.save(ROOT + "/data/build/dem32.npy", h.astype(np.float32))
    print("dem", h.shape, "min", h.min(), "max", h.max())


if __name__ == "__main__":
    main()
