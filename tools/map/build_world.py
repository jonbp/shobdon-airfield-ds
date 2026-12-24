#!/usr/bin/env python3
"""Build nitrofs/world.bin: the streamed 164 x 164 km world.

File layout (little endian, offsets absolute unless noted):
  0   char[4] 'SHBW', u32 version, u32 regions_per_side, u32 off_l4mesh, u32 off_l4tex, u32 off_regions
  l4mesh  : 400 mesh records (8192 m chunks)
  l4tex   : 400 x u32 offset + end;   blob = pal[16] | u16 lzlen64 | LZT(64x64) | LZT(128x128, for the map screen)
  regions : 1600 x u32 offset + end
  region  : 85 mesh records (64 L0, 16 L1, 4 L2, 1 L3; row-major), 86 x u32 blob offset (region relative),
            66 x u16 first object of each L0 chunk (+ end, + padding), objects, blobs
  blob    : pal[16] u16, LZT 8192
  object  : u8 type, x, z (2 m), rot (256 = 180 deg), a, b (m), h (trees 1/4 m, buildings 1/2 m), var; buildings come first
Mesh record (80 bytes): s16 height[25] in 1/32 m, u8 light[25], u8 flags, s16 min, s16 max
"""
import ctypes
import json
import math
import concurrent.futures as cf
import os
import struct
import sys
import time

import numpy as np
from PIL import Image

import geo
import raster
import tilepack as T
from raster import IDX, PAL

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
N = geo.REGIONS
FIELDS = json.load(open(ROOT + "/data/build/airfields.json"))
F_AIRFIELD = 1

OBJ_BROAD, OBJ_CONIFER, OBJ_BUSH, OBJ_HOUSE, OBJ_BARN, OBJ_CHURCH, OBJ_BLOCK, OBJ_SHED = range(8)
MAX_BUILDINGS, MAX_TREES = 88, 34       # per chunk; the same numbers are in source/world.h
_merge = ctypes.CDLL(ROOT + "/build/libbmerge.dylib")
_merge.bmerge.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_float, ctypes.c_float]


# ---------------------------------------------------------------- terrain
def seg_dist(X, Z, a, b):
    dx, dz = b[0] - a[0], b[1] - a[1]
    L2 = dx * dx + dz * dz
    t = np.clip(((X - a[0]) * dx + (Z - a[1]) * dz) / L2, 0, 1)
    return np.hypot(X - a[0] - t * dx, Z - a[1] - t * dz)


def flatten(h):
    """Blend the DEM into a plane around every airfield."""
    n = h.shape[0]
    for f in FIELDS:
        R = 2600
        i0, i1 = max(0, int((f["x"] - R + geo.HALF) // 32)), min(n, int((f["x"] + R + geo.HALF) // 32))
        j0, j1 = max(0, int((f["z"] - R + geo.HALF) // 32)), min(n, int((f["z"] + R + geo.HALF) // 32))
        X, Z = np.meshgrid(np.arange(i0, i1) * 32.0 - geo.HALF, np.arange(j0, j1) * 32.0 - geo.HALF)
        d = np.min([seg_dist(X, Z, r["a"], r["b"]) for r in f["runways"]], axis=0)
        p = f["plane"]
        plane = p[0] + p[1] * (X - f["x"]) + p[2] * (Z - f["z"])
        w = np.clip((760 - d) / 400, 0, 1)          # 1 inside 360 m, 0 beyond 760 m
        w = w * w * (3 - 2 * w)
        sub = h[j0:j1, i0:i1]
        h[j0:j1, i0:i1] = sub * (1 - w) + plane * w
    return h


def make_meshes():
    """Per-level vertex grids of height (1/32 m) and light."""
    h = flatten(np.load(ROOT + "/data/build/dem32.npy").astype(np.float64))
    levels = []
    sun = np.array([-0.50, 0.62, 0.60])             # from the south-west (x east, y up, z south)
    sun /= np.linalg.norm(sun)
    base = h[::4, ::4]                              # 128 m posts
    # slopes from a lightly smoothed DEM so shading shows more relief than the mesh alone
    k = np.ones(5) / 5
    sm = np.apply_along_axis(lambda v: np.convolve(np.pad(v, 2, "edge"), k, "valid"), 0, h)
    sm = np.apply_along_axis(lambda v: np.convolve(np.pad(v, 2, "edge"), k, "valid"), 1, sm)
    gz, gx = np.gradient(sm, 32.0)
    ex = 2.2                                        # relief exaggeration for shading only
    nrm = np.sqrt((gx * ex) ** 2 + (gz * ex) ** 2 + 1)
    lit = (-gx * ex * sun[0] + sun[1] - gz * ex * sun[2]) / nrm
    light = np.clip(23 + (lit - sun[1]) * 26, 5, 31)[::4, ::4]
    H = np.round(base * 32).astype(np.int16)
    for L in range(5):
        s = 1 << L
        levels.append((H[::s, ::s], np.round(light[::s, ::s]).astype(np.uint8)))
    np.save(ROOT + "/data/build/h128.npy", H)
    return levels


def near_airfield(x0, z0, size):
    cx, cz = x0 + size / 2, z0 + size / 2
    for f in FIELDS:
        for r in f["runways"]:
            if seg_dist(np.array(cx), np.array(cz), r["a"], r["b"]) < size * 0.72 + 30:
                return True
    return False


def mesh_rec(levels, L, i, j):
    """Chunk (i, j) of level L counted from the NW corner of the world."""
    H, Li = levels[L]
    hh = H[j * 4:j * 4 + 5, i * 4:i * 4 + 5]
    ll = Li[j * 4:j * 4 + 5, i * 4:i * 4 + 5]
    S = geo.CHUNK << L
    fl = F_AIRFIELD if L < 4 and near_airfield(i * S - geo.HALF, j * S - geo.HALF, S) else 0
    return hh.astype("<i2").tobytes() + ll.tobytes() + bytes([fl]) + struct.pack("<hh", int(hh.min()), int(hh.max()))


# ---------------------------------------------------------------- scatter objects
def obb(ring):
    """Oriented box of a footprint using its longest edge direction (pixels)."""
    p = np.array(ring, float)
    e = np.roll(p, -1, 0) - p
    k = int(np.argmax((e ** 2).sum(1)))
    a = math.atan2(e[k][1], e[k][0])
    c, s = math.cos(a), math.sin(a)
    u, v = p[:, 0] * c + p[:, 1] * s, -p[:, 0] * s + p[:, 1] * c
    cu, cv = (u.min() + u.max()) / 2, (v.min() + v.max()) / 2
    lu, lv = u.max() - u.min(), v.max() - v.min()
    if lv > lu:
        lu, lv, a = lv, lu, a + math.pi / 2
    return cu * c - cv * s, cu * s + cv * c, lu, lv, a % math.pi


def cut(p, a, b, c):
    """The part of polygon p where a x + b y >= c."""
    out = []
    for q, r in zip(p, p[1:] + p[:1]):
        u, v = a * q[0] + b * q[1] - c, a * r[0] + b * r[1] - c
        if u >= 0:
            out.append(q)
        if (u >= 0) != (v >= 0):
            t = u / (u - v)
            out.append((q[0] + (r[0] - q[0]) * t, q[1] + (r[1] - q[1]) * t))
    return out


def ring_area(p):
    return abs(sum(q[0] * r[1] - r[0] * q[1] for q, r in zip(p, p[1:] + p[:1]))) / 2


def parts(ring, depth=3):
    """Boxes that follow a footprint: L, U and curved shapes are halved until each piece fills its box."""
    cx, cy, lu, lv, ang = obb(ring)
    a = ring_area(ring)
    if not depth or a < 18 or a > 0.68 * lu * lv:           # (18 px = 290 m2)
        return [(cx, cy, lu, lv, ang, a)]
    c, s = math.cos(ang), math.sin(ang)
    out = []
    for k in (1, -1):
        h = cut(ring, c * k, s * k, (cx * c + cy * s) * k)
        if len(h) > 2 and ring_area(h) > 3:
            out += parts(h, depth - 1)
    return out


def region_objects(x0, z0, im, aux, churches):
    n = im.shape[0]
    chunks = [[] for _ in range(64)]
    m = geo.MPP
    # keep clear zones around runways
    AXx = x0 + (np.arange(n) + 0.5) * m
    AXz = z0 + (np.arange(n) + 0.5) * m
    clear = np.zeros((n, n), bool)
    for f in FIELDS:
        if abs(f["x"] - x0 - 2048) > 6000 or abs(f["z"] - z0 - 2048) > 6000:
            continue
        X, Z = np.meshgrid(AXx, AXz)
        for r in f["runways"]:
            L = r["len"]
            ux, uz = (r["b"][0] - r["a"][0]) / L, (r["b"][1] - r["a"][1]) / L
            t = (X - r["a"][0]) * ux + (Z - r["a"][1]) * uz
            d = np.abs((X - r["a"][0]) * uz - (Z - r["a"][1]) * ux)
            out = np.maximum(np.maximum(-t, t - L), 0)
            clear |= (out < 420) & (d < 45 + r["width"] / 2 + out * 0.12)
            if f["code"] == "EGBS":                 # hand-modelled apron area north of the runway
                clear |= (t > 150) & (t < L + 60) & (d < 330) & ((X - r["a"][0]) * uz - (Z - r["a"][1]) * ux > 0)
    # buildings: every footprint, joined into rows until the chunk is within its limit
    cls = aux["cls"]
    foot = [[] for _ in range(64)]
    for a, r, h in aux["buildings"]:
        r = [tuple(q) for q in r]
        cx, cy = sum(q[0] for q in r) / len(r), sum(q[1] for q in r) / len(r)
        if not (-60 < cx < n + 60 and -60 < cy < n + 60):
            continue
        ch = a < 1200 and any(abs(cx - c[0]) * m < 25 and abs(cy - c[1]) * m < 25 for c in churches)
        for cx, cy, lu, lv, ang, part in [(*obb(r), a / m / m)] if ch else parts(r):
            ix, iy = int(cx), int(cy)
            if 0 <= ix < n and 0 <= iy < n and cx >= 0 and cy >= 0 and not clear[iy, ix]:
                foot[(iy >> 7) * 8 + (ix >> 7)].append((cx * m, cy * m, lu * m / 2, lv * m / 2, ang, part * m * m, h or 5, ch))
    for q, f in enumerate(foot):
        if not f:
            continue
        town = len(f) > 40
        box = np.array(f, np.float32)
        k = _merge.bmerge(box.ctypes.data, len(f), MAX_BUILDINGS, 0.12, 2.0)
        out = []
        for x, y, hu, hv, ang, area, h, ch in box[:k].tolist():
            if hv > hu:
                hu, hv, ang = hv, hu, ang + math.pi / 2
            fill = min(1, area / (4 * hu * hv))
            hv *= max(0.7, min(1, fill * 1.25))     # gaps between joined houses must not become extra building
            lu, lv = 2 * hu, 2 * hv
            ix, iy = min(n - 1, int(x / m)), min(n - 1, int(y / m))
            c = cls[iy, ix]
            seed = ix * 7 + iy * 13
            if ch:
                t, hh = OBJ_CHURCH, 7
            elif h >= 12:
                t, hh = OBJ_BLOCK, min(h, 120)
            elif c == IDX["industrial"] and area > 260:
                t, hh = (OBJ_SHED, max(6, min(h, 11)))
            elif lv > 17 or area > 900 and lv > 13:
                t, hh = (OBJ_BLOCK if seed % 3 else OBJ_SHED, max(6, h)) if town else (OBJ_BARN, max(5.5, min(h, 11)))
            elif area > 330 and not town and lu < 60 and lv > 10:
                t, hh = OBJ_BARN, 5
            else:
                t, hh = OBJ_HOUSE, 5 if h <= 5 else min(h * 0.8, 9)
            out.append((lu * lv * (hh + 3), (t, int((x % 512) / 2), int((y % 512) / 2), int((ang % math.pi) / math.pi * 256) & 255,
                                             min(255, max(4, round(lu))), min(255, max(4, round(lv))), round(hh * 2), seed & 255)))
        out.sort(key=lambda o: -o[0])               # biggest first: they are drawn furthest away
        chunks[q] = [o for _, o in out[:MAX_BUILDINGS]]
    # trees
    wood = cls == 250
    inner = wood.copy()
    inner[1:-1, 1:-1] = wood[1:-1, 1:-1] & wood[:-2, 1:-1] & wood[2:, 1:-1] & wood[1:-1, :-2] & wood[1:-1, 2:]
    edge = wood & ~inner & ~clear
    inner &= ~clear
    is_hedge = ((im == IDX["hedge"]) | (im == IDX["hedge_lit"])) & ~clear
    urb = ((cls == 254) & (im == IDX["hedge_lit"])) & ~clear
    con = im == IDX["conifer"]
    for q in range(64):
        cy, cx = divmod(q, 8)
        s = np.s_[cy * 128:cy * 128 + 128, cx * 128:cx * 128 + 128]
        rng = np.random.default_rng(int((x0 + geo.HALF) / 4096) * 1000003 + int((z0 + geo.HALF) / 4096) * 7919 + q)
        area = wood[s].mean()
        picks = []
        for mask, cnt, kind in ((edge[s], int(4 + 26 * min(1, area * 2)), 0), (inner[s], int(26 * area), 0),
                                (is_hedge[s], 13 if area < 0.7 else 4, 1), (urb[s], 6, 2)):
            pts = np.flatnonzero(mask)
            if len(pts) and cnt:
                for p in rng.choice(pts, min(cnt, len(pts)), replace=False):
                    picks.append((int(p) >> 7, int(p) & 127, kind))
        for py, px, kind in picks[:min(MAX_TREES, max(14, 46 - len(chunks[q])))]:
            r = rng.random()
            if kind == 0:
                conif = con[s][py, px] or (area > 0.5 and r < 0.35)
                t, hh = (OBJ_CONIFER, 14 + 8 * rng.random()) if conif else (OBJ_BROAD, 11 + 7 * rng.random())
            elif kind == 1:
                t, hh = (OBJ_BROAD, 7 + 7 * rng.random()) if r < 0.62 else (OBJ_BUSH, 2.5 + 2 * rng.random())
            else:
                t, hh = OBJ_BROAD, 5 + 5 * rng.random()
            chunks[q].append((t, px * 2 + int(rng.integers(2)), py * 2 + int(rng.integers(2)), 0, 0, 0,
                              int(hh * 4), int(rng.integers(256))))
    return [b"".join(struct.pack("<8B", *(v & 255 for v in o)) for o in c) for c in chunks]


# ---------------------------------------------------------------- regions
_levels = None


def init():
    global _levels
    H = np.load(ROOT + "/data/build/h128.npy")
    li = np.load(ROOT + "/data/build/light.npy")
    _levels = [(H[::1 << L, ::1 << L], li[::1 << L, ::1 << L]) for L in range(5)]


SHOBDON = json.load(open(ROOT + "/data/research/shobdon.json"))["airfield"]


def draw_shobdon(P, x0, z0, mpp):
    """Wartime slab, taxiways and aprons from the airfield survey."""
    def px(pts):
        return [((q[0] - x0) / mpp, (q[1] - z0) / mpp) for q in (geo.to_world(*p) for p in pts)]
    # the aerodrome itself is mown grass, not arable: recolour crops around the runway and hangars
    im = np.array(P.im)
    a, b = (geo.to_world(*e["threshold"]) for e in SHOBDON["runways"][0]["ends"])
    L = math.dist(a, b)
    ux, uz = (b[0] - a[0]) / L, (b[1] - a[1]) / L
    n = im.shape[0]
    X, Z = np.meshgrid(x0 + (np.arange(n) + 0.5) * mpp - a[0], z0 + (np.arange(n) + 0.5) * mpp - a[1])
    t, side = X * ux + Z * uz, X * uz - Z * ux                          # side > 0 is north of the runway
    crops = [IDX[c] for c in IDX if c.startswith(("pasture", "crop", "plough", "rape", "maize", "stubble", "stripe", "hedge"))]
    area = (t > -120) & (t < L + 120) & (side > -110) & (side < 345) & np.isin(im, crops)
    im[area] = IDX["grass"]
    P.im.paste(Image.fromarray(im))
    slab = px(SHOBDON["ww2_runway_slab"]["polygon"])
    P.d.polygon(slab, fill=IDX["slab"])
    im = np.array(P.im)                         # weeds and stains, broken up on a world-aligned hash
    ys, xs = np.nonzero(im == IDX["slab"])
    h = raster.hash2(xs + int(round(x0 / mpp)), ys + int(round(z0 / mpp)), 21) & 15
    im[ys, xs] = np.where(h < 5, IDX["slab_weed"], np.where(h < 7, IDX["moor2"], IDX["slab"]))
    P.im.paste(Image.fromarray(im))
    for t in SHOBDON["taxiways"]:
        c = "grass_mown" if t["surface"] == "grass" else "slab" if "disused" in t["name"] else "tarmac_old"
        P.line(px(t["path"]), IDX[c], t["width_m"] / mpp)
    for a in SHOBDON["aprons"]:
        P.d.polygon(px(a["polygon"]), fill=IDX["grass_mown" if a["surface"] == "grass" else "tarmac_old"])


def draw_runways(P, x0, z0, mpp):
    for f in FIELDS:
        if abs(f["x"] - x0 - 2048) > 7000 or abs(f["z"] - z0 - 2048) > 7000:
            continue
        for r in sorted(f["runways"], key=lambda r: r["surface"] != "grass"):
            a, b = [((q[0] - x0) / mpp, (q[1] - z0) / mpp) for q in (r["a"], r["b"])]
            L = math.dist(a, b)
            nx, ny = -(b[1] - a[1]) / L, (b[0] - a[0]) / L
            ux, uy = -ny, nx
            if f["code"] == "EGBS" and r["surface"] == "asphalt":
                draw_shobdon(P, x0, z0, mpp)
            for w, c in ((r["width"] / 2 + (0 if f["code"] == "EGBS" else 40), "grass"), (r["width"] / 2, "tarmac" if r["surface"] == "asphalt" else "grass_mown")):
                w /= mpp
                e = 15 if c == "grass" else 0
                q0, q1 = (a[0] - ny * -e, a[1] + nx * -e), (b[0] + ny * -e, b[1] - nx * -e)
                P.d.polygon([(q0[0] + nx * w, q0[1] + ny * w), (q1[0] + nx * w, q1[1] + ny * w),
                             (q1[0] - nx * w, q1[1] - ny * w), (q0[0] - nx * w, q0[1] - ny * w)], fill=IDX[c])


def build_region(arg):
    ri, rj = arg
    x0, z0 = ri * geo.REGION - geo.HALF, rj * geo.REGION - geo.HALF
    im, aux = raster.render(x0, z0, 1024, geo.MPP, extra=lambda P: draw_runways(P, x0, z0, geo.MPP))
    churches = aux["churches"]
    objs = region_objects(x0, z0, im, aux, churches)
    blobs, mesh = [], []
    for q in range(64):
        cy, cx = divmod(q, 8)
        ix, pal = T.reduce16(im[cy * 128:cy * 128 + 128, cx * 128:cx * 128 + 128])
        blobs.append(T.bgr555(pal) + T.lzt(T.pack4(ix)))
        mesh.append(mesh_rec(_levels, 0, ri * 8 + cx, rj * 8 + cy))
    rgb = PAL[im]
    for L in (1, 2, 3):
        rgb = T.half(rgb)
        n = 8 >> L
        for cy in range(n):
            for cx in range(n):
                ix, pal = T.quant16(rgb[cy * 128:cy * 128 + 128, cx * 128:cx * 128 + 128])
                blobs.append(T.bgr555(pal) + T.lzt(T.pack4(ix)))
                mesh.append(mesh_rec(_levels, L, ri * n + cx, rj * n + cy))
    return arg, pack_region(mesh, objs, blobs), T.half(rgb)


def pack_region(mesh, objs, blobs):
    blobs = [b + b"\0" * (-len(b) & 3) for b in blobs]
    first = [0]
    for o in objs:
        first.append(first[-1] + len(o) // 8)
    o = 85 * 80 + 86 * 4 + 66 * 2 + first[-1] * 8
    offs = []
    for b in blobs:
        offs.append(o)
        o += len(b)
    return b"".join(mesh) + struct.pack("<86I", *offs, o) + struct.pack("<66H", *first, 0) + b"".join(objs) + b"".join(blobs)


def main():
    t0 = time.time()
    os.makedirs(ROOT + "/nitrofs", exist_ok=True)
    levels = make_meshes()
    np.save(ROOT + "/data/build/light.npy", levels[0][1])
    todo = [(i, j) for j in range(N) for i in range(N)]
    order = sorted(todo, key=lambda a: (a[1] // 2, a[0]))           # locality for the tile cache
    l4rgb = np.zeros((N * 64, N * 64, 3), np.uint8)
    off = {}
    tmp = ROOT + "/data/build/world.tmp"
    head = 24
    l4mesh = b"".join(mesh_rec(levels, 4, i, j) for j in range(N // 2) for i in range(N // 2))
    with open(tmp, "wb") as f, cf.ProcessPoolExecutor(int(os.environ.get("JOBS", 8)), initializer=init) as pool:
        f.write(b"\0" * (head + len(l4mesh) + (N * N // 4 + 1) * 4 + (N * N + 1) * 4))
        for k, (a, blob, tiny) in enumerate(pool.map(build_region, order, chunksize=2)):
            off[a] = f.tell()
            f.write(blob)
            i, j = a
            l4rgb[j * 64:j * 64 + 64, i * 64:i * 64 + 64] = tiny
            if (k + 1) % 200 == 0:
                print(f"{k + 1}/{len(todo)} regions, {f.tell() >> 20} MiB, {time.time() - t0:.0f}s", flush=True)
        end = f.tell()
        l4off = []
        for j in range(N // 2):
            for i in range(N // 2):
                c = l4rgb[j * 128:j * 128 + 128, i * 128:i * 128 + 128]
                ix, pal = T.quant16(c)
                # 64x64 version shares the palette: nearest colour of the averaged texel
                h = T.half(c).astype(np.int32)
                d = ((h[:, :, None, :] - pal[None, None].astype(np.int32)) ** 2).sum(-1)
                small = T.lzt(T.pack4(np.argmin(d, -1).astype(np.uint8)))
                b = T.bgr555(pal) + struct.pack("<H", len(small)) + small + T.lzt(T.pack4(ix))
                l4off.append(f.tell())
                f.write(b + b"\0" * (-len(b) & 3))
        l4off.append(f.tell())
        f.seek(0)
        a, b = head + len(l4mesh), head + len(l4mesh) + len(l4off) * 4
        f.write(struct.pack("<4s5I", b"SHBW", 2, N, head, a, b))
        f.write(l4mesh)
        f.write(struct.pack(f"<{len(l4off)}I", *l4off))
        f.write(struct.pack(f"<{N * N + 1}I", *[off[a] for a in todo], end))
    os.replace(tmp, ROOT + "/nitrofs/world.bin")
    Image.fromarray(l4rgb).save(ROOT + "/data/build/overview.png")
    print(f"world.bin {os.path.getsize(ROOT + '/nitrofs/world.bin') / 2**20:.1f} MiB in {time.time() - t0:.0f}s")


def patch(regions):
    """Rebuild a few regions in place: new blobs go to the end of world.bin and the index is updated."""
    init()
    with open(ROOT + "/nitrofs/world.bin", "r+b") as f:
        off = struct.unpack("<4s5I", f.read(24))[5]
        for i, j in regions:
            _, blob, _ = build_region((i, j))
            f.seek(0, 2)
            at = f.tell()
            f.write(blob)
            f.seek(off + (j * N + i) * 4)
            f.write(struct.pack("<I", at))
            print(f"region {i},{j}: {len(blob)} bytes at {at}")


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "--patch":
        patch([tuple(map(int, a.split(","))) for a in sys.argv[2:]])
        sys.exit()
    if len(sys.argv) > 1:                       # quick look at one region
        levels = make_meshes()
        np.save(ROOT + "/data/build/light.npy", levels[0][1])
        init()
        t = time.time()
        a, b, tiny = build_region((int(sys.argv[1]), int(sys.argv[2])))
        print("region", a, len(b) >> 10, "KiB", round(time.time() - t, 2), "s")
    else:
        main()
