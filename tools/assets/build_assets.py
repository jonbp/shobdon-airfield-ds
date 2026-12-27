#!/usr/bin/env python3
"""Convert artwork, airfields, gazetteer, models and sounds to nitrofs/ binaries."""
import json
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
sys.path[:0] = [ROOT + "/tools/map", ROOT + "/tools/assets"]
import geo  # noqa: E402

GFX = ROOT + "/assets/gfx/"
OUT = ROOT + "/nitrofs/"


def pal555(im, n):
    p = np.array(im.getpalette()[:n * 3] + [0] * (n * 3), np.uint16)[:n * 3].reshape(-1, 3) >> 3
    return (p[:, 0] | p[:, 1] << 5 | p[:, 2] << 10).astype("<u2").tobytes()


def write(name, data):
    os.makedirs(os.path.dirname(OUT + name), exist_ok=True)
    with open(OUT + name, "wb") as f:
        f.write(data)
    print(f"  {name:22}{len(data):8} bytes")


# ---------------------------------------------------------------- 2D graphics
def title_logo():
    """The name of the game in its sizes, packed: where each begins (u16), then row by row
    0nnnnnnn: n + 1 pixels as in the row above; 10nnnnnn c: n + 1 of colour c; 11cccccc: one of colour c."""
    im = Image.open(GFX + "title_logo.png")
    a = np.array(im)
    assert im.mode == "P" and a.shape[1] == 256 and a.shape[0] % 64 == 0 and a.max() < 64
    size = a.shape[0] // 64
    where, body = [], b""
    for k in range(size):
        where.append(size * 2 + len(body))
        above = np.zeros(256, np.uint8)
        for row in a[k * 64:k * 64 + 64]:
            best, step = [0] * 257, [None] * 256             # the fewest bytes from here to the end of the row
            same = run = 0
            for x in range(255, -1, -1):
                same = same + 1 if row[x] == above[x] else 0
                run = run + 1 if x < 255 and row[x] == row[x + 1] else 1
                best[x], step[x] = min([(best[x + 1] + 1, (1, bytes([0xC0 | row[x]])))]
                                       + [(best[x + n] + 1, (n, bytes([n - 1]))) for n in {min(same, 128), min(same, 128) // 2} if n]
                                       + [(best[x + n] + 2, (n, bytes([0x80 | n - 1, row[x]]))) for n in {min(run, 64)}], key=lambda c: c[0])
            x = 0
            while x < 256:
                n, code = step[x]
                body += code
                x += n
            above = row
    data = struct.pack(f"<{size}H", *where) + body
    assert len(data) < 1 << 16
    return data


def graphics():
    # full-screen 8bpp images: 512-byte palette + pixels
    for n in ("title_top", "title_bottom", "panel", "cockpit_highwing", "cockpit_canopy", "cockpit_biplane",
              "cockpit_glider", "cockpit_warbird", "cockpit_airliner", "cockpit_fastjet"):
        im = Image.open(GFX + n + ".png")
        assert im.size == (256, 192) and im.mode == "P"
        write(f"gfx/{n}.bin", pal555(im, 256) + im.tobytes())
    write("gfx/title_logo.bin", title_logo())
    im = Image.open(GFX + "hangar.png")                         # small pictures of the flyable aircraft, one below the other
    assert im.width == 48 and im.height % 27 == 0 and im.mode == "P"
    write("gfx/hangar.bin", pal555(im, 256) + im.tobytes())
    g = b""
    for n in ("asi120", "asi200", "asi400", "asi800", "alt", "vsi", "rpm", "g", "ai", "di", "tc", "vsi6", "n1"):
        im = Image.open(GFX + f"gauge_{n}.png")
        assert im.size == (64, 64)
        g += im.tobytes()
    write("gfx/gauges.bin", g)
    f = b""
    for n, h in (("font8", 48), ("font16", 96)):
        a = (np.array(Image.open(GFX + n + ".png")) != 0).astype(np.uint8)
        assert a.shape == (h, 128)
        ch = h // 6
        for c in range(96):
            cell = a[(c // 16) * ch:(c // 16 + 1) * ch, (c % 16) * 8:(c % 16 + 1) * 8]
            f += bytes(int(sum(int(b) << i for i, b in enumerate(row))) for row in cell)
    write("gfx/fonts.bin", f)
    # 3D textures, same order as the enum in source/textures.h
    names = ["tex_tree_broad", "tex_tree_conifer", "tex_bush", "tex_house_wall", "tex_house_white", "tex_roof", "tex_barn",
             "tex_hangar_wall", "tex_hangar_door", "tex_tower", "tex_church", "tex_runway", "tex_grass", "rwy_digits", "tex_cloud", "tex_office", "tex_shed", "tex_overcast"]
    clear = {"tex_tree_broad", "tex_tree_conifer", "tex_bush", "tex_cloud"}
    head, body = struct.pack("<I", len(names)), b""
    for n in names:
        im = Image.open(GFX + n + ".png")
        a = np.array(im)
        assert a.max() < 16, n
        d = (a[:, 0::2] | a[:, 1::2] << 4).astype(np.uint8).tobytes()
        head += struct.pack("<HHII", im.width, im.height, int(n in clear), len(body)) + pal555(im, 16)
        body += d
    write("gfx/textures.bin", head + body)
    im = Image.open(ROOT + "/data/build/overview.png")          # whole-map picture for the airfield chooser
    im = im.resize((192, 192), Image.Resampling.LANCZOS).quantize(200, dither=Image.Dither.NONE)
    p = np.array(im.getpalette()[:600]).reshape(-1, 3)
    a = np.array(im) + 1
    pal = np.zeros((256, 3), int)
    pal[1:1 + len(p)] = p
    q = (pal >> 3)
    write("gfx/overview.bin", (q[:, 0] | q[:, 1] << 5 | q[:, 2] << 10).astype("<u2").tobytes() + a.astype(np.uint8).tobytes())


def icon():
    """ndstool wants colour 0 flagged as transparent."""
    im = Image.open(GFX + "icon.png")
    im.save(ROOT + "/assets/icon.png", transparency=0)


# ---------------------------------------------------------------- airfields and structures
KIND = {"box": 0, "hangar": 1, "tower": 2, "nissen": 3, "caravan": 4, "windsock": 5, "mast": 6, "part": 7}

# What photographs of 2016 to 2020 show on Shobdon's buildings (docs/research/shobdon-airfield.md), drawn only from close by.
# Along the building's long axis, across it (+ is south or west), height of its foot, then its size the same way (all in metres), walls, top
WHITE, DARK, GLASS, GREY = "#e4e8e6", "#1c2022", "#4c6880", "#8c9494"
PARTS = {
    "main_hangar": [(-36.8, 0, 0, 0.4, 11.0, 6.3, "#22282a", GREY), (-36.7, -11.4, 0.2, 0.4, 9.6, 6.4, "#c4cac8", GREY), (-36.7, 11.4, 0.2, 0.4, 9.6, 6.4, "#c4cac8", GREY),
                    (-36.9, 0, 6.7, 0.8, 44.0, 0.5, "#5c686c", "#5c686c")],                              # the doors, one open, and their rail
    "clubhouse_nissen": [p for u in (-10.5, -3.5, 3.5, 10.5) for p in ((u, 3.0, 0.9, 2.8, 2.0, 2.0, WHITE, "#34383a"), (u, 4.05, 1.4, 1.9, 0.2, 1.1, GLASS, WHITE))] +      # dormers
                        [(-17.9, 2.1, 1.0, 0.2, 1.2, 1.4, GLASS, WHITE), (-17.9, -2.3, 1.0, 0.2, 1.2, 1.4, GLASS, WHITE), (-18.9, -0.2, 0, 2.2, 2.4, 2.6, DARK, DARK),   # west end: windows and porch
                         (17.9, 0, 1.1, 0.2, 1.7, 1.4, GLASS, WHITE), (12.5, -0.6, 3.6, 0.35, 0.35, 1.9, "#7c4830", DARK), (6.5, 0, 3.7, 1.0, 1.0, 0.7, DARK, DARK),      # east end, stove pipe, vent
                         (-20.0, 4.6, 0, 0.25, 0.25, 12.5, "#5a5048", DARK), (-15.0, 7.0, 0, 0.2, 0.2, 9.0, "#5a5048", DARK)] +                                          # aerial masts
                        [p for u, v, c in ((23.5, -4.6, "#a4a8ac"), (26.0, -4.4, "#20304c"), (28.5, -4.2, "#404448"))
                         for p in ((u, v, 0.3, 1.8, 4.2, 0.75, c, c), (u, v, 1.05, 1.6, 2.2, 0.55, GLASS, c))],                                                          # cars
    "microlight_office": [(u, 4.25, 1.0, 1.7, 0.2, 1.0, GLASS, WHITE) for u in (-5.0, -1.7, 1.7, 5.0)] +
                         [p for u, c in ((-6.0, "#a83028"), (-3.2, "#d8dcdc"), (2.4, "#284878"), (5.2, "#386848"))
                          for p in ((u, 12.0, 0.3, 1.8, 4.2, 0.75, c, c), (u, 12.0, 1.05, 1.6, 2.2, 0.55, GLASS, c))],
    "east_hangar_small": [(0, 9.75, 0, 13.0, 0.3, 4.0, "#a4acac", GREY)],
    "tiger_hangar": [(-24.8, 10.7, 0, 21.0, 0.3, 3.9, "#a4aca8", GREY), (-1.1, 10.7, 0, 18.7, 0.3, 3.9, "#a4aca8", GREY), (24.0, 10.7, 1.6, 3.0, 0.2, 1.4, WHITE, WHITE)],
    "tiger_offices": [(0, 8.0, 2.4, 5.0, 0.3, 1.9, WHITE, WHITE), (-5.0, 8.0, 0.9, 2.2, 0.3, 1.2, GLASS, WHITE), (5.0, 8.0, 0.9, 2.2, 0.3, 1.2, GLASS, WHITE)],
    "fire_and_bowser_compound": [(-2.0, 2.0, 0.3, 9.0, 2.3, 0.9, DARK, DARK), (-2.8, 2.0, 1.2, 7.2, 2.4, 1.9, "#f0f0ec", "#f8f8f4"), (2.2, 2.0, 1.2, 1.8, 2.3, 1.6, "#f0f0ec", WHITE),    # the fuel bowser
                                 (0, -3.0, 0.4, 6.8, 2.4, 2.3, "#c02c20", "#d8d8d0"), (3.0, -3.0, 1.5, 1.0, 2.45, 0.9, GLASS, "#c02c20")],                                                  # and the fire tender
}


def rgb15(c):
    c = c.lstrip("#")
    r, g, b = (int(c[i:i + 2], 16) >> 3 for i in (0, 2, 4))
    return r | g << 5 | b << 10


def shobdon_structs(f):
    d = json.load(open(ROOT + "/data/research/shobdon.json"))
    # surveyed thresholds replace the map-derived ones
    rws = d["airfield"]["runways"]
    for src, dst in zip(rws[:2], f["runways"]):
        e = {x["ident"][:2]: geo.to_world(*x["threshold"]) for x in src["ends"]}
        dst["a"], dst["b"] = e["08"], e["26"]
        dst["width"], dst["len"] = src["width_m"], src["length_m"]
    out = []

    def add(kind, x, z, l, w, brg, h, rise, wall, roof, var=0):      # var: 1 = as at Shobdon, in its own colours; parts: height of the foot, 1/8 m
        # brg: true bearing of the long axis -> angle of the unit vector in (x east, z south)
        ang = math.radians(brg - 90)
        out.append(struct.pack("<hhhhhhhHHBB", round((x - f["x"]) * 32), round((z - f["z"]) * 32), round(l * 16), round(w * 16),
                               round(ang / math.pi * 16384), round(h * 32), round(rise * 32), rgb15(wall), rgb15(roof), KIND[kind], var))

    for s in d["structures"]:
        if s.get("exists") == "unconfirmed" or s.get("zone") == "near_airfield":
            continue
        x, z = geo.to_world(*s["centre"])
        l, w, h, b = s["length_m"], s["width_m"], s["height_m"], s["heading_deg"]
        k = s["kind"]
        if k in ("windsock", "mast"):
            add(k, x, z, 1, 1, b, h, 0, s["wall_colour"], s["roof_colour"])
        elif k == "tower":
            add("tower", x, z, l, w, b, h, 0, s["wall_colour"], s["roof_colour"], 1)
        elif k == "nissen":
            add("nissen", x, z, l, w, b, h, 0, s["wall_colour"], s["roof_colour"])
        elif k == "caravan_site":
            units = s.get("units") or []
            pts = [geo.to_world(*(u["centre"] if isinstance(u, dict) else u)) for u in units][:16]
            if not pts:
                ang = math.radians(b - 90)
                ux, uz = math.cos(ang), math.sin(ang)
                pts = [(x + ux * (i - 3) * 26 - uz * j * 22, z + uz * (i - 3) * 26 + ux * j * 22) for i in range(7) for j in (-0.5, 0.5)]
            for i, (px, pz) in enumerate(pts):
                add("caravan", px, pz, 8 + (i % 3), 3, b + (0 if i % 2 else 90), 2.7, 0, "#f0f0e8", "#e8e8e0")
        elif s["id"] in ("glider_trailer_park",):
            ang = math.radians(b - 90)
            for i in range(5):
                add("caravan", x + math.cos(ang) * (i - 2) * 6, z + math.sin(ang) * (i - 2) * 6, 8, 1.6, b + 90, 1.8, 0, "#f8f8f8", "#f8f8f8")
        elif k in ("signals",) or h < 1 or s["id"] == "fire_and_bowser_compound":
            continue
        else:
            big = k == "hangar" or l * w > 900
            rise = {"gable": min(w * 0.17, h * 0.4), "mono": 0, "flat": 0, "barrel": h * 0.4}.get(s["roof"], 0)
            add("hangar" if big else "box", x, z, l, w, b, h - rise, rise, s["wall_colour"], s["roof_colour"], int(big))
    at = {s["id"]: s for s in d["structures"]}
    for n, parts in PARTS.items():
        x, z = geo.to_world(*at[n]["centre"])
        ang = math.radians(at[n]["heading_deg"] - 90)
        for u, v, foot, l, w, h, wall, top in parts:
            add("part", x + math.cos(ang) * u - math.sin(ang) * v, z + math.sin(ang) * u + math.cos(ang) * v, l, w, at[n]["heading_deg"], h, 0, wall, top, round(foot * 8))
    # Kingspan works and the other large sheds nearby come from the map's own building layer.
    return out


def airfields():
    F = json.load(open(ROOT + "/data/build/airfields.json"))
    F = [f for f in F if max(abs(f["x"]), abs(f["z"])) < 79000]     # too close to the map edge for an approach
    body, tab = b"", b""
    for f in F:
        st = shobdon_structs(f) if f["code"] == "EGBS" else generic_structs(f)
        rw = b""
        for r in f["runways"]:
            rw += struct.pack("<ffffHBBBB", r["a"][0], r["a"][1], r["b"][0], r["b"][1], round(r["width"] * 10),
                              r["lo"], r["hi"], int(r["surface"] == "grass"), 0) + b"\0\0"
        for _ in range(3 - len(f["runways"])):
            rw += b"\0" * 24
        rec = struct.pack("<16s6sBBfffffhH", f["name"].encode()[:15], f["code"].encode()[:5], len(f["runways"]), len(st),
                          f["x"], f["z"], *f["plane"], f["elev_ft"], len(body) // 20) + rw
        assert len(rec) == 48 + 72, len(rec)
        tab += rec
        body += b"".join(st)
    write("airfields.bin", struct.pack("<HH", len(F), len(body) // 20) + tab + body)


def generic_structs(f):
    """A plausible hangar line and tower for airfields without a survey (hard-runway ones only)."""
    r = f["runways"][0]
    if r["surface"] == "grass":
        L = r["len"]
        ux, uz = (r["b"][0] - r["a"][0]) / L, (r["b"][1] - r["a"][1]) / L
        x, z = r["a"][0] - uz * 60 + ux * 60 - f["x"], r["a"][1] + ux * 60 + uz * 60 - f["z"]
        brg = r["bearing"]
        return [struct.pack("<hhhhhhhHHBB", round(x * 32), round(z * 32), 32, 32, 0, 6 * 32, 0, 0x7FFF, 0x7FFF, KIND["windsock"], 0),
                struct.pack("<hhhhhhhHHBB", round((x + ux * 40) * 32), round((z + uz * 40) * 32), 18 * 16, 12 * 16,
                            round(math.radians(brg - 90) / math.pi * 16384), 4 * 32, 48, rgb15("#8c9c88"), rgb15("#6c7468"), KIND["hangar"], 0)]
    L = r["len"]
    ux, uz = (r["b"][0] - r["a"][0]) / L, (r["b"][1] - r["a"][1]) / L
    best = None
    for side in (1, -1):                         # put the apron on the side clear of the other runways
        d = side * (r["width"] / 2 + 95)
        cx, cz = r["a"][0] + ux * L * 0.45 - uz * d, r["a"][1] + uz * L * 0.45 + ux * d
        clear = 1e9
        for q in f["runways"][1:]:
            for t in np.linspace(0, 1, 15):
                clear = min(clear, math.hypot(q["a"][0] + (q["b"][0] - q["a"][0]) * t - cx, q["a"][1] + (q["b"][1] - q["a"][1]) * t - cz))
        if best is None or clear > best[0]:
            best = (clear, d)
    d = best[1]
    out = []
    ang = round(math.radians(r["bearing"] - 90) / math.pi * 16384)
    for i, (k, l, w, h, rise, wc, rc) in enumerate((("hangar", 45, 30, 7, 4, "#8c9c88", "#6c7468"), ("hangar", 40, 28, 7, 3, "#a8a8a0", "#787878"),
                                                    ("tower", 8, 8, 10, 0, "#f0f0f0", "#a0a0a0"), ("box", 24, 10, 4, 1.5, "#d8d0c0", "#885848"),
                                                    ("windsock", 1, 1, 7, 0, "#ffffff", "#ffffff"))):
        t = L * 0.45 + (i - 1.5) * 62
        dd = d + (0 if k != "windsock" else (-45 if d > 0 else 45))
        x, z = r["a"][0] + ux * t - uz * dd - f["x"], r["a"][1] + uz * t + ux * dd - f["z"]
        if abs(x) > 1000 or abs(z) > 1000:
            continue
        out.append(struct.pack("<hhhhhhhHHBB", round(x * 32), round(z * 32), l * 16, w * 16, ang, h * 32, round(rise * 32), rgb15(wc), rgb15(rc), KIND[k], 0))
    return out


def places():
    g = json.load(open(ROOT + "/data/build/gazetteer.json"))
    rec = []
    H = geo.HALF
    seen = set()
    rank = {"city": 0, "town": 1, "village": 2}

    def asc(s):
        import unicodedata
        return unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()[:19]
    for p in sorted(g["places"], key=lambda p: (rank[p["class"]], p["rank"])):
        k = (p["name"], round(p["x"] / 1500), round(p["z"] / 1500))
        if not p["name"] or k in seen:
            continue
        seen.add(k)
        rec.append((rank[p["class"]], p["x"], p["z"], asc(p["name"])))
    pk = sorted((p for p in g["peaks"] if p["ele"]), key=lambda p: -p["ele"])
    chosen = []
    for p in pk:                                 # most prominent-looking peaks, spaced out
        if len(chosen) >= 160:
            break
        near = math.hypot(p["x"], p["z"]) < 20000
        if all(math.hypot(p["x"] - q["x"], p["z"] - q["z"]) > (2500 if near else 6000) for q in chosen):
            chosen.append(p)
    rec += [(3, p["x"], p["z"], asc(p["name"])) for p in chosen]
    b = struct.pack("<I", len(rec))
    for r, x, z, n in rec:
        b += struct.pack("<HHB19s", int((x + H) / 4), int((z + H) / 4), r, n.encode()[:18])
    write("places.bin", b)


if __name__ == "__main__":
    graphics()
    icon()
    airfields()
    places()
    import models
    write("models.bin", models.build())
    write("craft.bin", models.build_craft())
    import sounds
    sounds.build(write)
    import music
    music.build(write)
