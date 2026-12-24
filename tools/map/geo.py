"""Shared geometry for the map pipeline.

World space is metres, x = east, z = SOUTH (so it matches texture rows), with the
origin at the centre of runway 08/26 at Shobdon.  It is Web Mercator scaled by
cos(lat0), which keeps the projection conformal and accurate to ~0.6 % at the
north/south edges of the map.
"""
import math

LAT0, LON0 = 52.241700, -2.881100
R = 6378137.0
K0 = math.cos(math.radians(LAT0))

CHUNK = 512                 # metres covered by a level-0 chunk
LEVELS = 5                  # L0..L4  (512 m .. 8192 m)
REGION = CHUNK << 3         # 4096 m: unit of packing (one L3 chunk)
REGIONS = 40                # regions per side -> 163.84 km
HALF = REGION * REGIONS // 2
TEX = 128                   # texels per chunk side
MPP = CHUNK / TEX           # 4 m per texel at L0
CELLS = 4                   # mesh cells per chunk side


def merc(lat, lon):
    return (R * math.radians(lon), R * math.asinh(math.tan(math.radians(lat))))


_MX0, _MY0 = merc(LAT0, LON0)


def to_world(lat, lon):
    mx, my = merc(lat, lon)
    return (mx - _MX0) * K0, -(my - _MY0) * K0


def to_latlon(x, z):
    mx, my = x / K0 + _MX0, -z / K0 + _MY0
    return math.degrees(math.atan(math.sinh(my / R))), math.degrees(mx / R)


def tile_size(zoom):
    """World metres per tile side."""
    return 2 * math.pi * R / (1 << zoom) * K0


def tile_origin(zoom, tx, ty):
    """World coordinates of a tile's top-left (NW) corner."""
    s = 2 * math.pi * R / (1 << zoom)
    mx, my = tx * s - math.pi * R, math.pi * R - ty * s
    return (mx - _MX0) * K0, -(my - _MY0) * K0


def tile_range(zoom, x0, z0, x1, z1):
    """Inclusive tile index range covering a world rectangle."""
    ox, oz = tile_origin(zoom, 0, 0)
    s = tile_size(zoom)
    return (math.floor((x0 - ox) / s), math.floor((z0 - oz) / s),
            math.floor((x1 - ox) / s), math.floor((z1 - oz) / s))
