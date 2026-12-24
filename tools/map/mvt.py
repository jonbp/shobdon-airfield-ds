"""Minimal Mapbox Vector Tile (protobuf) decoder - no third-party dependencies."""
import struct


def _varint(b, i):
    r = s = 0
    while True:
        c = b[i]
        i += 1
        r |= (c & 0x7F) << s
        if c < 0x80:
            return r, i
        s += 7


def _fields(b):
    i, n = 0, len(b)
    while i < n:
        k, i = _varint(b, i)
        wt = k & 7
        if wt == 0:
            v, i = _varint(b, i)
        elif wt == 2:
            ln, i = _varint(b, i)
            v = b[i:i + ln]
            i += ln
        elif wt == 5:
            v = b[i:i + 4]
            i += 4
        elif wt == 1:
            v = b[i:i + 8]
            i += 8
        else:
            raise ValueError(f"unsupported wire type {wt}")
        yield k >> 3, v


def _packed(b):
    out, i, n = [], 0, len(b)
    while i < n:
        v, i = _varint(b, i)
        out.append(v)
    return out


def _zz(n):
    return (n >> 1) ^ -(n & 1)


def _value(b):
    for f, v in _fields(b):
        if f == 1:
            return v.decode("utf-8", "replace")
        if f == 2:
            return struct.unpack("<f", v)[0]
        if f == 3:
            return struct.unpack("<d", v)[0]
        if f == 4:
            return v - (1 << 64) if v >= 1 << 63 else v
        if f == 5:
            return v
        if f == 6:
            return _zz(v)
        if f == 7:
            return bool(v)
    return None


def _geometry(cmds, gtype):
    """Returns a list of parts; each part is a list of (x, y) tile coordinates."""
    parts, cur, x, y, i = [], [], 0, 0, 0
    while i < len(cmds):
        c = cmds[i]
        i += 1
        op, cnt = c & 7, c >> 3
        if op == 1:
            for _ in range(cnt):
                x += _zz(cmds[i])
                y += _zz(cmds[i + 1])
                i += 2
                if cur:
                    parts.append(cur)
                cur = [(x, y)]
        elif op == 2:
            for _ in range(cnt):
                x += _zz(cmds[i])
                y += _zz(cmds[i + 1])
                i += 2
                cur.append((x, y))
        elif op == 7:
            if cur:
                parts.append(cur)
            cur = []
    if cur:
        parts.append(cur)
    return parts


def decode(data):
    """bytes -> {layer: {"extent": int, "features": [(gtype, props, parts)]}}

    gtype: 1 point, 2 line, 3 polygon (rings are not closed explicitly).
    """
    layers = {}
    for f, v in _fields(data):
        if f != 3:
            continue
        name, extent, keys, vals, feats = None, 4096, [], [], []
        for f2, v2 in _fields(v):
            if f2 == 1:
                name = v2.decode()
            elif f2 == 2:
                feats.append(v2)
            elif f2 == 3:
                keys.append(v2.decode())
            elif f2 == 4:
                vals.append(_value(v2))
            elif f2 == 5:
                extent = v2
        out = []
        for fb in feats:
            tags, gt, geom = [], 0, []
            for f3, v3 in _fields(fb):
                if f3 == 2:
                    tags = _packed(v3)
                elif f3 == 3:
                    gt = v3
                elif f3 == 4:
                    geom = _packed(v3)
            props = {keys[tags[j]]: vals[tags[j + 1]] for j in range(0, len(tags), 2)}
            out.append((gt, props, _geometry(geom, gt)))
        layers[name] = {"extent": extent, "features": out}
    return layers


def ring_area(r):
    a = 0
    for (x0, y0), (x1, y1) in zip(r, r[1:] + r[:1]):
        a += x0 * y1 - x1 * y0
    return a / 2
