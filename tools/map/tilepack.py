"""16-colour quantisation, down-sampling and LZT compression of map chunks."""
import ctypes
import os

import numpy as np
from PIL import Image

import geo
import raster

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
_lib = ctypes.CDLL(os.path.join(ROOT, "build/liblzt.dylib"))


def lzt(data: bytes) -> bytes:
    out = ctypes.create_string_buffer(len(data) * 2 + 64)
    n = _lib.lzt_compress(data, len(data), out)
    return out.raw[:n]


def unlzt(data: bytes, n: int) -> bytes:
    out = ctypes.create_string_buffer(n + 64)
    _lib.lzt_decompress(data, out, n)
    return out.raw[:n]


# squared distance between world palette colours (weights ~ perceptual)
_p = raster.PAL.astype(np.int32)
_W = np.array([3, 5, 2])
DIST = (((_p[:, None] - _p[None]) ** 2) * _W).sum(-1)


def reduce16(idx):
    """Exact-colour chunk: keep the 16 most valuable world colours, remap the rest."""
    cnt = np.bincount(idx.ravel(), minlength=len(_p)).astype(np.int64)
    used = np.flatnonzero(cnt)
    keep = list(used)
    while len(keep) > 16:                  # merge the colour whose loss hurts least
        k = np.array(keep)
        d = DIST[np.ix_(k, k)].copy()
        np.fill_diagonal(d, 1 << 30)
        i = int(np.argmin(d.min(1) * cnt[k]))
        j = int(np.argmin(d[i]))
        cnt[k[j]] += cnt[k[i]]
        keep.pop(i)
    k = np.array(sorted(keep))
    lut = np.argmin(DIST[:, k], axis=1).astype(np.uint8)
    return lut[idx], raster.PAL[k]


def quant16(rgb):
    """Averaged-colour chunk: adaptive 16-colour palette, no dithering."""
    im = Image.fromarray(rgb).quantize(16, method=Image.Quantize.MEDIANCUT, kmeans=1, dither=Image.Dither.NONE)
    pal = np.array(im.getpalette()[:48], np.uint8).reshape(-1, 3)
    pal = np.vstack([pal, np.zeros((16 - len(pal), 3), np.uint8)]) if len(pal) < 16 else pal
    return np.array(im), pal


def half(rgb):
    a = rgb.astype(np.uint16)
    return ((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2] + 2) >> 2).astype(np.uint8)


def pack4(ix):
    return (ix[:, 0::2] | ix[:, 1::2] << 4).astype(np.uint8).tobytes()


def bgr555(pal):
    p = pal.astype(np.uint16) >> 3
    v = p[:, 0] | p[:, 1] << 5 | p[:, 2] << 10
    out = np.zeros(16, "<u2")
    out[:len(v)] = v
    return out.tobytes()


def simplify(ix, colours, tol):
    """Lossy pre-pass: replace a texel by its left/upper neighbour when nearly equal."""
    p = colours.astype(np.int32)
    d = (((p[:, None] - p[None]) ** 2) * _W).sum(-1)
    out = ix.copy()
    for y in range(out.shape[0]):
        if y:
            m = d[out[y], out[y - 1]] <= tol
            out[y][m] = out[y - 1][m]
    return out
