#!/usr/bin/env python3
"""Scan all vector tiles for airfields, places and peaks -> data/build/gazetteer.json"""
import json
import math
import multiprocessing as mp
import os

import geo
import mvt

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
VEC = ROOT + "/data/cache/vec"


def scan(fn):
    z, x, y = map(int, fn[:-4].split("_"))
    d = open(f"{VEC}/{fn}", "rb").read()
    if not d:
        return []
    ox, oz = geo.tile_origin(z, x, y)
    out = []
    for name, L in mvt.decode(d).items():
        if name not in ("aeroway", "aerodrome_label", "place", "mountain_peak"):
            continue
        k = geo.tile_size(z) / L["extent"]
        for g, p, parts in L["features"]:
            w = [[(round(ox + a * k, 1), round(oz + b * k, 1)) for a, b in q] for q in parts]
            if name == "aeroway" and p.get("class") != "runway":
                continue
            # points are repeated in neighbouring tiles' buffers: keep only the owner's copy
            if g == 1 and not (0 <= parts[0][0][0] < L["extent"] and 0 <= parts[0][0][1] < L["extent"]):
                continue
            out.append((name, g, {q: v for q, v in p.items() if ":" not in q}, w))
    return out


def main():
    files = sorted(os.listdir(VEC))
    with mp.Pool(8) as pool:
        feats = [f for r in pool.imap_unordered(scan, files, chunksize=64) for f in r]
    lines, polys, labels, places, peaks = [], [], [], [], []
    H = geo.HALF - 600
    for name, g, p, w in feats:
        if name == "aeroway":
            (lines if g == 2 else polys).extend((q, p) for q in w if len(q) > 1)
            continue
        x, z = w[0][0]
        if abs(x) > H or abs(z) > H:
            continue
        nm = p.get("name_en") or p.get("name") or ""
        if name == "aerodrome_label":
            labels.append({"name": nm, "icao": p.get("icao") or "", "x": x, "z": z, "class": p.get("class")})
        elif name == "place" and p.get("class") in ("city", "town", "village"):
            places.append({"name": nm, "class": p["class"], "rank": p.get("rank", 9), "x": x, "z": z})
        elif name == "mountain_peak" and nm:
            peaks.append({"name": nm, "ele": p.get("ele", 0), "x": x, "z": z})
    # Join runway centreline fragments that were cut at tile borders: cluster collinear pieces.
    segs = []
    for q, p in lines:
        a, b = q[0], q[-1]
        L = math.dist(a, b)
        if L < 20:
            continue
        segs.append([a, b, p.get("ref", "")])
    merged = True
    while merged:
        merged = False
        for i in range(len(segs)):
            for j in range(i + 1, len(segs)):
                a, b, r = segs[i]
                c, d, r2 = segs[j]
                la, lb = math.dist(a, b), math.dist(c, d)
                ux, uz = (b[0] - a[0]) / la, (b[1] - a[1]) / la
                vx, vz = (d[0] - c[0]) / lb, (d[1] - c[1]) / lb
                if abs(ux * vz - uz * vx) > 0.06:
                    continue
                if any(abs((q[0] - a[0]) * uz - (q[1] - a[1]) * ux) > 9 for q in (c, d)):
                    continue
                t = sorted((q[0] - a[0]) * ux + (q[1] - a[1]) * uz for q in (c, d))
                if t[0] > la + 60 or t[1] < -60:
                    continue
                pts = sorted([a, b, c, d], key=lambda q: (q[0] - a[0]) * ux + (q[1] - a[1]) * uz)
                segs[i] = [pts[0], pts[-1], r or r2]
                segs.pop(j)
                merged = True
                break
            if merged:
                break
    out = {"runways": [{"a": s[0], "b": s[1], "ref": s[2], "len": round(math.dist(s[0], s[1]))} for s in segs],
           "runway_polys": [q for q, _ in polys], "labels": labels, "places": places, "peaks": peaks}
    os.makedirs(ROOT + "/data/build", exist_ok=True)
    json.dump(out, open(ROOT + "/data/build/gazetteer.json", "w"))
    print(len(files), "tiles;", {k: len(v) for k, v in out.items()})


if __name__ == "__main__":
    main()
