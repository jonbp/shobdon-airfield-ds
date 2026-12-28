#!/usr/bin/env python3
"""Where lamps are lit at night -> nitrofs/lights.bin, from the buildings in nitrofs/world.bin.  Run it after build_world.py.

The world is 640 x 640 squares of 256 m, and a square is lit if there are a few buildings in it.  The file (little endian):
  u16 block[80 * 80]   blocks of 2 km: which of their 4 x 4 squares of 512 m have anything lit (bit = row * 4 + column)
  u16 first[800]       for every eighth block: how many such squares of 512 m come before it
  u8  quarter[]        half a byte for each of those: which of its 2 x 2 squares of 256 m are lit; the low half comes first
"""
import os
import struct
import sys

import numpy as np

import geo

ROOT = geo.__file__.rsplit("/tools/", 1)[0]
N = geo.REGIONS
SIDE = N * 16                                               # squares of 256 m
FEWEST = 4                                                  # buildings that make a hamlet: a farm alone stays dark


def buildings():
    """How many in each square of 256 m."""
    count = np.zeros((SIDE, SIDE), int)
    with open(ROOT + "/nitrofs/world.bin", "rb") as f:
        head = struct.unpack("<4s5I", f.read(24))
        assert head[0] == b"SHBW" and head[2] == N
        f.seek(head[5])
        at = struct.unpack(f"<{N * N + 1}I", f.read((N * N + 1) * 4))
        for r in range(N * N):
            f.seek(at[r] + 85 * 80 + 86 * 4)
            first = struct.unpack("<66H", f.read(132))
            objs = np.frombuffer(f.read(first[64] * 8), np.uint8).reshape(-1, 8)
            chunk = np.repeat(np.arange(64), np.diff(first[:65]))
            house = (objs[:, 0] >= 3) & (objs[:, 0] <= 7)       # OBJ_HOUSE .. OBJ_SHED
            c, x, z = chunk[house], objs[house, 1] >> 7, objs[house, 2] >> 7
            np.add.at(count, (r // N * 16 + (c >> 3) * 2 + z, r % N * 16 + (c & 7) * 2 + x), 1)
    return count


def main():
    lit = buildings() >= FEWEST
    blocks, first, quarter = [], [], []
    for b in range(80 * 80):
        if b % 8 == 0:
            first.append(len(quarter))
        z, x = b // 80 * 8, b % 80 * 8
        mask = 0
        for k in range(16):
            q = lit[z + k // 4 * 2:z + k // 4 * 2 + 2, x + k % 4 * 2:x + k % 4 * 2 + 2].ravel()
            if q.any():
                mask |= 1 << k
                quarter.append(int(q @ [1, 2, 4, 8]))
        blocks.append(mask)
    assert len(quarter) < 65536
    quarter += [0] * (len(quarter) & 1)
    out = struct.pack("<6400H", *blocks) + struct.pack("<800H", *first) + bytes(a | b << 4 for a, b in zip(quarter[::2], quarter[1::2]))
    open(ROOT + "/nitrofs/lights.bin", "wb").write(out)
    print(f"lights.bin {len(out)} bytes, {lit.sum()} squares lit")
    if len(sys.argv) > 1:                                   # a picture, to have a look at
        from PIL import Image
        Image.fromarray((lit * 255).astype(np.uint8)).resize((SIDE * 2, SIDE * 2), 0).save(sys.argv[1])


if __name__ == "__main__":
    main()
