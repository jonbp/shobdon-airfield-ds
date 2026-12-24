#!/usr/bin/env python3
"""Download the source data for the map (cached in data/cache, resumable).

* Vector map: OpenFreeMap planet tiles (OpenMapTiles schema, (c) OpenStreetMap contributors)
* Elevation : Terrain Tiles on AWS (terrarium encoding)
"""
import concurrent.futures as cf
import http.client
import json
import os
import ssl
import sys
import threading
import time
import gzip
from urllib.parse import urlparse

import geo

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "../.."))
CACHE = os.path.join(ROOT, "data/cache")
UA = {"User-Agent": "ds-homebrew-map/1.0", "Accept-Encoding": "gzip"}
VEC_Z, DEM_Z = 14, 12
_tl = threading.local()


def get(url, tries=5):
    u = urlparse(url)
    for a in range(tries):
        try:
            c = getattr(_tl, u.netloc, None)
            if c is None:
                c = http.client.HTTPSConnection(u.netloc, timeout=30, context=ssl.create_default_context())
                setattr(_tl, u.netloc, c)
            c.request("GET", u.path, headers=UA)
            r = c.getresponse()
            body = r.read()
            if r.status in (204, 404):
                return b""
            if r.status != 200:
                raise IOError(f"HTTP {r.status}")
            return gzip.decompress(body) if r.getheader("Content-Encoding") == "gzip" else body
        except Exception:
            setattr(_tl, u.netloc, None)
            if a == tries - 1:
                raise
            time.sleep(0.5 * 2 ** a)


def main():
    os.makedirs(CACHE, exist_ok=True)
    meta_path = os.path.join(CACHE, "openfreemap.json")
    if not os.path.exists(meta_path):
        open(meta_path, "wb").write(get("https://tiles.openfreemap.org/planet"))
    tmpl = json.load(open(meta_path))["tiles"][0]
    jobs = []
    pad = 200
    for kind, z, ext in (("vec", VEC_Z, "pbf"), ("dem", DEM_Z, "png")):
        os.makedirs(f"{CACHE}/{kind}", exist_ok=True)
        x0, y0, x1, y1 = geo.tile_range(z, -geo.HALF - pad, -geo.HALF - pad, geo.HALF + pad, geo.HALF + pad)
        for ty in range(y0, y1 + 1):
            for tx in range(x0, x1 + 1):
                p = f"{CACHE}/{kind}/{z}_{tx}_{ty}.{ext}"
                if not os.path.exists(p):
                    url = (tmpl.format(z=z, x=tx, y=ty) if kind == "vec" else
                           f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{tx}/{ty}.png")
                    jobs.append((url, p))
    print(f"{len(jobs)} tiles to fetch", flush=True)
    done = total = 0
    t0 = time.time()

    def work(j):
        d = get(j[0])
        tmp = j[1] + ".part"
        with open(tmp, "wb") as f:
            f.write(d)
        os.replace(tmp, j[1])
        return len(d)

    with cf.ThreadPoolExecutor(12) as ex:
        for n in ex.map(work, jobs):
            done += 1
            total += n
            if done % 2000 == 0:
                print(f"{done}/{len(jobs)} {total >> 20} MiB {time.time() - t0:.0f}s", flush=True)
    print(f"complete: {done} tiles, {total >> 20} MiB in {time.time() - t0:.0f}s", flush=True)


if __name__ == "__main__":
    sys.exit(main())
