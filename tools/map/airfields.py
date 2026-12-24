#!/usr/bin/env python3
"""Turn OSM runway centrelines into the game's airfield table -> data/build/airfields.json

Positions/lengths come from the map data.  Surfaces and widths are not in the vector
tiles, so they are curated here (widths of smaller strips are approximate).
"""
import json
import math
import re

import numpy as np

import geo

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
A, G = "asphalt", "grass"
# (search name or ICAO, display name, code, {ref or index: (surface, width)}, default)
TABLE = [
    ("EGBS", "Shobdon", "EGBS", {0: (A, 18), 1: (G, 25)}, None),
    ("EGCW", "Welshpool", "EGCW", {}, (A, 18)),
    ("EGCV", "Sleap", "EGCV", {"05/23G": (G, 20)}, (A, 18)),
    ("EGOS", "RAF Shawbury", "EGOS", {}, (A, 45)),
    ("EGOE", "RAF Ternhill", "EGOE", {}, (A, 45)),
    ("EGCT", "Tilstock", "EGCT", {}, (A, 18)),
    ("EGWC", "RAF Cosford", "EGWC", {"06 Grass/24 Grass": (G, 30)}, (A, 46)),
    ("EGBO", "Halfpenny Green", "EGBO", {}, (A, 29)),
    ("EGBB", "Birmingham", "EGBB", {}, (A, 45)),
    ("EGBM", "Tatenhill", "EGBM", {}, (A, 28)),
    ("EGBJ", "Gloucestershire", "EGBJ", {}, (A, 34)),
    ("EGBP", "Cotswold", "EGBP", {"08-26 G": (G, 30)}, (A, 45)),
    ("EGVA", "RAF Fairford", "EGVA", {}, (A, 60)),
    ("EGVL", "Little Rissington", "EGVL", {}, (A, 45)),
    ("EGFH", "Swansea", "EGFH", {}, (A, 30)),
    ("EGTW", "Oaksey Park", "EGTW", {}, (G, 30)),
    ("EGCY", "South Cerney", "EGCY", {}, (G, 40)),
    ("Midland Gliding Club", "Long Mynd", "MGC", {}, (G, 40)),
    ("South Wales Gliding Club", "Usk", "USK", {}, (G, 40)),
    ("Bristol & Gloucestershire Gliding Club", "Nympsfield", "NYM", {}, (G, 40)),
    ("Bidford Gliding Club", "Bidford", "BID", {}, (G, 30)),
    ("Aston Down Airfield", "Aston Down", "ASD", {}, (A, 45)),
    ("Seighford Airfield", "Seighford", "SEI", {}, (A, 40)),
    ("Ledbury", "Ledbury", "LED", {}, (G, 20)),
    ("Berrow", "Berrow", "BER", {}, (G, 20)),
    ("Lane Farm", "Lane Farm", "LAN", {}, (G, 20)),
    ("Shelsley-Beauchamp Airstrip", "Shelsley", "SHE", {}, (G, 20)),
    ("Abergavenny Airstrip", "Abergavenny", "ABE", {}, (G, 20)),
    ("Sandford Hall Airstrip", "Sandford Hall", "SAN", {}, (G, 20)),
    ("Llangarron Private Airstrip", "Llangarron", "LLA", {}, (G, 20)),
]


def main():
    g = json.load(open(ROOT + "/data/build/gazetteer.json"))
    out = []
    used = set()
    for key, name, code, special, default in TABLE:
        lab = next(l for l in g["labels"] if key in (l["icao"], l["name"]))
        rw = [r for r in g["runways"]
              if math.dist((lab["x"], lab["z"]), ((r["a"][0] + r["b"][0]) / 2, (r["a"][1] + r["b"][1]) / 2)) < 2200
              and r["len"] >= 380 and id(r) not in used]
        rw.sort(key=lambda r: -r["len"])
        res = []
        for i, r in enumerate(rw[:3]):
            used.add(id(r))
            surf, w = special.get(r["ref"], special.get(i, default)) or default
            a, b = r["a"], r["b"]
            brg = math.degrees(math.atan2(b[0] - a[0], -(b[1] - a[1]))) % 360
            if brg >= 180:
                a, b, brg = b, a, brg - 180
            n = round(brg / 10) or 36
            if n > 18 and n != 36:
                n -= 18
            m = re.match(r"\D*(\d\d)\D+(\d\d)", r["ref"])       # published designators win over geometry
            if m and abs(int(m[1]) - n) <= 2:
                n = int(m[1])
            elif m and abs(int(m[2]) - n) <= 2:
                n = int(m[2])
            lo, hi = n, (n + 18 - 1) % 36 + 1
            if lo > hi:
                lo, hi, a, b, brg = hi, lo, b, a, brg + 180
            # a = threshold you cross when landing on runway `lo`
            res.append({"lo": lo, "hi": hi, "a": a, "b": b, "len": r["len"], "width": w,
                        "surface": surf, "bearing": round(brg % 360, 2)})
        assert res, name
        cx = sum(r["a"][0] + r["b"][0] for r in res[:1]) / 2
        cz = sum(r["a"][1] + r["b"][1] for r in res[:1]) / 2
        out.append({"name": name, "code": code, "x": round(cx, 1), "z": round(cz, 1), "runways": res})
    # plane fit per airfield
    h = np.load(ROOT + "/data/build/dem32.npy")

    def sample(x, z):
        fx, fz = (x + geo.HALF) / 32, (z + geo.HALF) / 32
        i, j = int(fx), int(fz)
        tx, tz = fx - i, fz - j
        return ((h[j, i] * (1 - tx) + h[j, i + 1] * tx) * (1 - tz) + (h[j + 1, i] * (1 - tx) + h[j + 1, i + 1] * tx) * tz)

    for f in out:
        P, H = [], []
        for r in f["runways"]:
            for t in np.linspace(0, 1, 25):
                x, z = r["a"][0] + (r["b"][0] - r["a"][0]) * t, r["a"][1] + (r["b"][1] - r["a"][1]) * t
                P.append((1, x - f["x"], z - f["z"]))
                H.append(sample(x, z))
        P, H = np.array(P), np.array(H)
        # ridge term: with a single runway the cross-slope is unconstrained -> keep it level
        reg = np.diag([0, 2e4, 2e4])
        c = np.linalg.solve(P.T @ P + reg, P.T @ H)
        f["plane"] = [round(float(c[0]), 3), round(float(c[1]), 6), round(float(c[2]), 6)]
        f["elev_ft"] = round(float(c[0]) * 3.28084)
        f["fit_err"] = round(float(np.abs(P @ c - H).max()), 1)
    json.dump(out, open(ROOT + "/data/build/airfields.json", "w"), indent=1)
    for f in out:
        print(f"{f['code']:5}{f['name']:18}{f['x']/1000:7.1f}{f['z']/1000:7.1f} {f['elev_ft']:5}ft err {f['fit_err']}m ",
              " ".join(f"{r['lo']:02}/{r['hi']:02}:{r['len']}x{r['width']}{r['surface'][0]}" for r in f["runways"]))


if __name__ == "__main__":
    main()
