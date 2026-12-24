"""Rasterises OpenFreeMap vector tiles into a 4 m/pixel land-class/colour image.

Everything that is not in the map data (field boundaries, crops, woodland
texture) is synthesised from a hash of world position so that it is seamless and
reproducible.
"""
import functools
import os

import numpy as np
from PIL import Image, ImageDraw

import geo
import mvt

CACHE = os.path.join(geo.__file__.rsplit("/tools/", 1)[0], "data/cache")

# ---- world palette -------------------------------------------------------
_names = {}
_rgb = []


def _c(name, r, g, b):
    _names[name] = len(_rgb)
    _rgb.append((r, g, b))


# fields (index order matters: FIELD0 .. FIELD0+11)
_c("pasture0", 96, 144, 56)
_c("pasture1", 112, 160, 64)
_c("pasture2", 80, 128, 48)
_c("pasture3", 128, 168, 72)
_c("pasture4", 104, 136, 64)
_c("crop0", 144, 160, 72)
_c("crop1", 176, 176, 88)
_c("crop2", 200, 184, 104)
_c("plough", 136, 104, 72)
_c("rape", 216, 200, 56)
_c("maize", 72, 112, 40)
_c("stubble", 192, 168, 112)
# darker tramline / mowing-stripe partner of each field colour
for i in range(12):
    r, g, b = _rgb[i]
    _c(f"stripe{i}", r * 15 // 16, g * 15 // 16, b * 15 // 16)
_c("hedge", 48, 80, 32)
_c("hedge_lit", 64, 96, 40)
_c("wood0", 40, 72, 32)
_c("wood1", 56, 88, 40)
_c("wood2", 32, 56, 24)
_c("conifer", 32, 64, 40)
_c("moor0", 120, 120, 64)
_c("moor1", 136, 112, 72)
_c("moor2", 104, 112, 56)
_c("rock", 136, 136, 128)
_c("scrub", 88, 112, 48)
_c("orchard", 72, 120, 48)
_c("grass", 120, 168, 72)
_c("grass_mown", 136, 184, 80)
_c("golf", 128, 192, 88)
_c("urban0", 136, 136, 104)
_c("urban1", 112, 128, 80)
_c("industrial", 152, 152, 144)
_c("roof_red", 152, 88, 64)
_c("roof_grey", 112, 112, 120)
_c("roof_light", 184, 184, 184)
_c("road_minor", 168, 168, 152)
_c("road_main", 184, 184, 176)
_c("road_big", 144, 144, 152)
_c("road_line", 232, 232, 224)
_c("track", 160, 144, 104)
_c("rail", 96, 88, 88)
_c("water", 56, 104, 144)
_c("water_deep", 48, 88, 136)
_c("stream", 64, 112, 136)
_c("sand", 208, 192, 144)
_c("tarmac", 104, 104, 112)
_c("tarmac_old", 136, 136, 136)
_c("quarry", 176, 168, 152)
_c("slab", 136, 128, 112)
_c("slab_weed", 112, 120, 80)

PAL = np.array(_rgb, np.uint8)
IDX = dict(_names)
FARM = 255      # placeholder class: "synthesise a field here"


@functools.lru_cache(maxsize=96)
def load_tile(z, x, y):
    try:
        d = open(f"{CACHE}/vec/{z}_{x}_{y}.pbf", "rb").read()
    except FileNotFoundError:
        return {}
    return mvt.decode(d) if d else {}


def hash2(ix, iy, seed):
    """Vectorised integer hash -> uint32."""
    h = (ix.astype(np.int64) * 374761393 + iy.astype(np.int64) * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    h = ((h ^ (h >> 16)) * 2654435769) & 0xFFFFFFFF
    return (h ^ (h >> 15)).astype(np.uint32)


FIELD_CELL = 210.0
_FIELD_WEIGHTS = np.array([22, 18, 15, 9, 11, 7, 4, 3, 4, 1.2, 5, 2.5], float)
_FIELD_CDF = np.cumsum(_FIELD_WEIGHTS) / _FIELD_WEIGHTS.sum()


def fields(x0, z0, n, mpp):
    """Procedural hedged field pattern.  Returns (field colour idx, hedge mask)."""
    xs = x0 + (np.arange(n) + 0.5) * mpp
    zs = z0 + (np.arange(n) + 0.5) * mpp
    X, Z = np.meshgrid(xs, zs)
    # gentle domain warp keeps the boundaries from being ruler-straight everywhere
    wx = X + 26 * np.sin(Z / 310.0 + 1.3) + 11 * np.sin(Z / 97.0 + X / 400.0)
    wz = Z + 26 * np.sin(X / 270.0 + 0.4) + 11 * np.sin(X / 113.0 - Z / 380.0)
    # rotate the lattice slowly over large distances
    u, v = wx / FIELD_CELL, wz / (FIELD_CELL * 0.8)
    iu, iv = np.floor(u).astype(np.int64), np.floor(v).astype(np.int64)
    best = np.full(X.shape, 1e9)
    second = np.full(X.shape, 1e9)
    bid = np.zeros(X.shape, np.uint32)
    for dj in (-1, 0, 1):
        for di in (-1, 0, 1):
            cu, cv = iu + di, iv + dj
            h = hash2(cu, cv, 7)
            px = cu + 0.15 + 0.7 * ((h & 0xFFFF) / 65535.0)
            pz = cv + 0.15 + 0.7 * ((h >> 16) / 65535.0)
            # blend of L1/L-inf metrics gives squarer, more field-like cells than Euclid
            ax, az = np.abs(u - px), np.abs(v - pz)
            d = np.maximum(ax, az) + 0.35 * np.minimum(ax, az)
            closer = d < best
            second = np.where(closer, best, np.minimum(second, d))
            bid = np.where(closer, h, bid)
            best = np.where(closer, d, best)
    edge = (second - best) * FIELD_CELL * 0.5
    r = ((bid >> 5) & 0xFFFF) / 65536.0
    kind = np.searchsorted(_FIELD_CDF, r).astype(np.uint8)
    # stripes along a per-field direction
    horiz = (bid & 16) != 0
    P = np.where(horiz, np.arange(n)[None, :] + int(round(x0 / mpp)), np.arange(n)[:, None] + int(round(z0 / mpp)))
    stripe = (P & 3) == 0
    arable = kind >= 5
    out = np.where(stripe & (arable | ((bid & 0xC0) == 0)), kind + 12, kind).astype(np.uint8)
    hedge = edge < mpp * 0.9
    gappy = (hash2(np.floor(X / 12).astype(np.int64), np.floor(Z / 12).astype(np.int64), 3) & 15) == 0
    return out, hedge & ~gappy, bid


def _world_parts(parts, ox, oz, s, x0, z0, mpp):
    return [[((ox + px * s - x0) / mpp, (oz + py * s - z0) / mpp) for px, py in p] for p in parts]


def _signed(p):
    return sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(p, p[1:] + p[:1]))


class Painter:
    """Paints class ids into an index image with sub-rectangle hole support."""

    def __init__(self, n):
        self.n = n
        self.im = Image.new("L", (n, n), FARM)
        self.d = ImageDraw.Draw(self.im)

    def poly(self, rings, val):
        outer = None
        for r in rings:
            if len(r) < 3:
                continue
            a = _signed(r)
            if a > 0 or outer is None:           # exterior ring (clockwise in tile space)
                self._flush(outer, val) if outer else None
                outer = [r, []]
            else:
                outer[1].append(r)
        if outer:
            self._flush(outer, val)

    def _flush(self, o, val):
        ring, holes = o
        xs = [p[0] for p in ring]
        ys = [p[1] for p in ring]
        bx0, by0 = max(0, int(min(xs)) - 1), max(0, int(min(ys)) - 1)
        bx1, by1 = min(self.n, int(max(xs)) + 2), min(self.n, int(max(ys)) + 2)
        if bx1 <= bx0 or by1 <= by0:
            return
        if not holes:
            self.d.polygon(ring, fill=val)
            return
        m = Image.new("1", (bx1 - bx0, by1 - by0), 0)
        md = ImageDraw.Draw(m)
        md.polygon([(x - bx0, y - by0) for x, y in ring], fill=1)
        for h in holes:
            md.polygon([(x - bx0, y - by0) for x, y in h], fill=0)
        self.im.paste(val, (bx0, by0), m)

    def line(self, pts, val, w):
        if len(pts) > 1:
            self.d.line(pts, fill=val, width=max(1, int(round(w))), joint="curve" if w > 2 else None)


ROADS = {   # class: (paint order, width metres, colour)
    "path": (0, 0, None), "track": (1, 3.5, "track"), "service": (2, 4, "road_minor"),
    "raceway": (2, 8, "tarmac"), "minor": (3, 5.5, "road_minor"), "tertiary": (4, 7, "road_minor"),
    "secondary": (5, 8.5, "road_main"), "primary": (6, 10, "road_main"), "trunk": (7, 13, "road_big"),
    "motorway": (8, 24, "road_big"), "rail": (9, 5, "rail"),
}


def render(x0, z0, n, mpp=geo.MPP, extra=None):
    """Render an n x n pixel square whose NW corner is world (x0, z0).

    Returns (colour index image uint8, aux) where aux holds building footprints and
    the raw class image used to scatter trees.
    """
    z = 14
    s = geo.tile_size(z) / 4096.0
    size = n * mpp
    tx0, ty0, tx1, ty1 = geo.tile_range(z, x0 - 40, z0 - 40, x0 + size + 40, z0 + size + 40)
    tiles = []
    for ty in range(ty0, ty1 + 1):
        for tx in range(tx0, tx1 + 1):
            t = load_tile(z, tx, ty)
            if t:
                tiles.append((t, *geo.tile_origin(z, tx, ty)))

    def feats(layer):
        for t, ox, oz in tiles:
            L = t.get(layer)
            if L:
                k = s * 4096.0 / L["extent"]
                for g, p, parts in L["features"]:
                    if layer == "building":         # those near a tile edge are in both tiles: keep one
                        parts = [r for r in parts if all(0 <= sum(q[i] for q in r) < len(r) * L["extent"] for i in (0, 1))]
                    yield g, p, _world_parts(parts, ox, oz, k, x0, z0, mpp)

    P = Painter(n)
    # --- area classes
    later = []
    for g, p, parts in feats("landcover"):
        if g != 3:
            continue
        c, sc = p.get("class"), p.get("subclass")
        if c == "wood":
            later.append((3, parts, 250))
        elif c == "grass":
            v = {"scrub": 251, "heath": 252, "golf_course": IDX["golf"], "park": IDX["grass"],
                 "recreation_ground": IDX["grass"], "village_green": IDX["grass"], "garden": IDX["grass"],
                 "grass": IDX["grass"], "fell": 252, "moor": 252, "tundra": 252}.get(sc)
            if v is not None:
                later.append((1, parts, v))
        elif c == "farmland":
            if sc in ("orchard", "plant_nursery", "vineyard"):
                later.append((2, parts, 253))
        elif c == "wetland":
            later.append((1, parts, 252))
        elif c == "rock":
            later.append((4, parts, IDX["rock"]))
        elif c == "sand":
            later.append((4, parts, IDX["sand"]))
    for g, p, parts in feats("landuse"):
        if g != 3:
            continue
        c = p.get("class")
        if c in ("residential", "suburb", "neighbourhood", "quarter"):
            later.append((0, parts, 254))
        elif c in ("industrial", "commercial", "retail", "railway", "bus_station"):
            later.append((2, parts, IDX["industrial"]))
        elif c in ("pitch", "playground", "stadium", "cemetery", "school", "university", "college", "hospital"):
            later.append((2, parts, IDX["grass"] if c != "hospital" else IDX["urban0"]))
        elif c == "quarry":
            later.append((4, parts, IDX["quarry"]))
        elif c == "track":
            later.append((2, parts, IDX["track"]))
    later.sort(key=lambda t: t[0])
    for _, parts, v in later:
        P.poly(parts, v)
    for g, p, parts in feats("water"):
        if g == 3:
            P.poly(parts, IDX["water"])
    cls = np.array(P.im)            # before linear features: used for scattering

    # --- synthesised ground cover
    fcol, hedge, fid = fields(x0, z0, n, mpp)
    ax = np.arange(n) + int(round(x0 / mpp))
    az = np.arange(n) + int(round(z0 / mpp))
    AX, AZ = np.meshgrid(ax, az)
    noise = hash2(AX & 31, AZ & 31, 11)          # periodic: compresses well, no visible seams
    coarse = hash2(AX >> 4, AZ >> 4, 5)
    img = cls.copy()
    farm = cls == FARM
    img[farm] = fcol[farm]
    img[farm & hedge] = IDX["hedge"]
    lit = farm & hedge & ((noise & 3) == 0)
    img[lit] = IDX["hedge_lit"]
    wood = cls == 250
    t = noise & 7
    wcol = np.where(t < 3, IDX["wood0"], np.where(t < 6, IDX["wood1"], IDX["wood2"]))
    img[wood] = wcol[wood]
    con = wood & ((coarse & 7) == 0) & (t > 3)
    img[con] = IDX["conifer"]
    scrub = cls == 251
    img[scrub] = np.where(t < 3, IDX["scrub"], np.where(t < 5, IDX["hedge_lit"], IDX["moor2"]))[scrub]
    moor = cls == 252
    img[moor] = np.where(t < 4, IDX["moor0"], np.where(t < 6, IDX["moor2"], IDX["moor1"]))[moor]
    orch = cls == 253
    img[orch] = np.where(((AX % 3) == 0) & ((AZ % 2) == 0), IDX["wood1"], IDX["orchard"])[orch]
    urb = cls == 254
    img[urb] = np.where(t < 3, IDX["urban1"], np.where(t < 5, IDX["urban0"], np.where(t < 7, IDX["pasture4"], IDX["hedge_lit"])))[urb]
    # field boundary also around woods and water edges reads nicely
    P.im = Image.fromarray(img)
    P.d = ImageDraw.Draw(P.im)

    # --- linear features
    for g, p, parts in feats("waterway"):
        if g == 2:
            c = p.get("class")
            w = {"river": 9, "canal": 9}.get(c, 3)
            for q in parts:
                P.line(q, IDX["water"] if w > 5 else IDX["stream"], w / mpp)
    roads = []
    for g, p, parts in feats("transportation"):
        c = p.get("class")
        if g != 2 or c not in ROADS or p.get("brunnel") == "tunnel":
            continue
        o, w, col = ROADS[c]
        if col is None:
            continue
        if p.get("ramp"):
            w = min(w, 8)
        roads.append((o, parts, w, col))
    roads.sort(key=lambda t: t[0])
    for o, parts, w, col in roads:             # hedge-lined verges for ordinary roads
        if 3 <= o <= 6:
            for q in parts:
                P.line(q, IDX["hedge"], w / mpp + 2)
    for o, parts, w, col in roads:
        for q in parts:
            P.line(q, IDX[col], w / mpp)
            if o == 8:
                P.line(q, IDX["road_line"], 1)
    for g, p, parts in feats("aeroway"):
        c = p.get("class")
        if g == 3 and c in ("runway", "taxiway", "apron"):
            P.poly(parts, IDX["tarmac"])
        elif g == 2 and c == "taxiway":
            for q in parts:
                P.line(q, IDX["tarmac_old"], 10 / mpp)
    if extra:
        extra(P)
    churches = [parts[0][0] for g, p, parts in feats("poi")
                if g == 1 and p.get("class") == "place_of_worship"]
    # --- buildings
    blds = []
    for g, p, parts in feats("building"):
        if g != 3:
            continue
        for r in parts:
            if len(r) < 3 or _signed(r) <= 0:
                continue
            a = abs(_signed(r)) / 2 * mpp * mpp
            if a < 25:
                continue
            blds.append((a, r, p.get("render_height") or 0))
            cx = int(r[0][0] * 7 + r[0][1] * 13)
            col = "roof_light" if a > 1500 else "roof_grey" if a > 400 or cx % 3 == 0 else "roof_red"
            if a > 60:
                P.d.polygon(r, fill=IDX[col])
            else:
                P.d.point((sum(q[0] for q in r) / len(r), sum(q[1] for q in r) / len(r)), fill=IDX[col])
    return np.array(P.im), {"cls": cls, "hedge": hedge & farm, "buildings": blds, "churches": churches}


if __name__ == "__main__":
    import sys
    import time
    x, z, n, mpp, out = float(sys.argv[1]), float(sys.argv[2]), int(sys.argv[3]), float(sys.argv[4]), sys.argv[5]
    t = time.time()
    im, aux = render(x, z, n, mpp)
    print("render", time.time() - t, "buildings", len(aux["buildings"]))
    Image.fromarray(PAL[im]).save(out)
