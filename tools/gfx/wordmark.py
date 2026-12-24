"""The SHOBDON / AIRFIELD / DS lock-up, drawn at any size."""
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

from gfxlib import C
from letterforms import layout, paste_text, track_to_fit


def dilate(m, r):
    """Round-ish dilation of an L mask by r pixels (box/octagon steps)."""
    r = int(round(r))
    a = m
    while r > 0:
        k = min(r, 4)
        sq = a.filter(ImageFilter.MaxFilter(2 * k + 1))
        # octagonal: intersect the square with a diagonal-limited copy
        k2 = max(1, int(round(k * .7)))
        d = Image.new("L", a.size, 0)
        for dx, dy in ((k, 0), (-k, 0), (0, k), (0, -k), (k2, k2), (-k2, k2), (k2, -k2), (-k2, -k2)):
            d = ImageChops.lighter(d, ImageChops.offset(a, dx, dy))
        a = ImageChops.lighter(d, a) if k > 1 else ImageChops.darker(sq, ImageChops.lighter(d, a))
        r -= k
    return a


def extrude(m, dx, dy):
    n = max(abs(int(dx)), abs(int(dy)), 1)
    out = m
    for i in range(1, n + 1):
        out = ImageChops.lighter(out, ImageChops.offset(m, round(dx * i / n), round(dy * i / n)))
    return out


def wordmark(im, x, y, w, k, two_tone=True, outline=1.6, drop=2.2, ds_gap=3.0, solid=False):
    """Composite onto RGBA image `im`. x, y, w are in design px; k = raster px per design px.

    solid fills the gaps between the big letters with the backing colour, for use over transparency.
    Returns the design-space height used.
    """
    W, H = im.size
    X = lambda v: int(round(v * k))
    _, unit = layout("SHOBDON", 100, 9)
    cap = w / unit * 100
    m = Image.new("L", (W, H), 0)
    paste_text(m, "SHOBDON", x * k, y * k, cap * k, 9)
    sh = cap * .46                                   # strip height
    sy = y + cap + cap * .15
    ds_w = sh * 1.62
    strip = Image.new("L", (W, H), 0)
    ds = Image.new("L", (W, H), 0)
    ImageDraw.Draw(strip).rectangle([X(x), X(sy), X(x + w - ds_w - ds_gap) - 1, X(sy + sh) - 1], fill=255)
    ImageDraw.Draw(ds).rectangle([X(x + w - ds_w), X(sy), X(x + w) - 1, X(sy + sh) - 1], fill=255)
    allm = ImageChops.lighter(m, ImageChops.lighter(strip, ds))
    ol = dilate(allm, outline * k)
    ex = extrude(ol, drop * k * .55, drop * k)
    if solid:
        e = np.asarray(ex) > 127
        hull = (np.maximum.accumulate(e, 1) & np.maximum.accumulate(e[:, ::-1], 1)[:, ::-1])
        ex = Image.fromarray((np.maximum(hull * 255, np.asarray(ex))).astype(np.uint8))
    ink = Image.new("RGBA", (W, H), C["green_dk"] + (255,))
    im.paste(ink, (0, 0), ex)
    # SHOBDON: cream with a warm lower half
    im.paste(Image.new("RGBA", (W, H), (248, 240, 208, 255)), (0, 0), m)
    if two_tone:
        cutm = m.copy()
        ImageDraw.Draw(cutm).rectangle([0, 0, W, X(y + cap * .56)], fill=0)
        im.paste(Image.new("RGBA", (W, H), (240, 208, 136, 255)), (0, 0), cutm)
    im.paste(Image.new("RGBA", (W, H), C["red"] + (255,)), (0, 0), strip)
    im.paste(Image.new("RGBA", (W, H), (248, 240, 208, 255)), (0, 0), ds)
    pad = sh * .19
    ch = sh - 2 * pad
    sw = w - ds_w - ds_gap                           # strip width
    ext = 1.22                                       # AIRFIELD is set in an extended cut
    tw_ = sw * .66
    t = Image.new("L", (int(tw_ / ext * k) + 4, int(ch * k) + 4), 0)
    paste_text(t, "AIRFIELD", 0, 0, ch * k, track_to_fit("AIRFIELD", ch, tw_ / ext))
    t = t.resize((int(t.width * ext), t.height), Image.LANCZOS)
    full = Image.new("L", (W, H), 0)
    tx = x + (sw - tw_) / 2
    full.paste(t, (X(tx), X(sy + pad)))
    # deco speed lines either side
    d = ImageDraw.Draw(full)
    bar = max(ch / 7, 1 / k)
    for i in range(3):
        yy = sy + pad + ch * (.5 + (i - 1) * .36) - bar / 2
        for x0, x1 in ((x + pad * 1.3, tx - pad * 1.6), (tx + tw_ + pad * 1.4, x + sw - pad * 1.3)):
            d.rectangle([X(x0), X(yy), X(x1) - 1, X(yy + bar) - 1], fill=255)
    im.paste(Image.new("RGBA", (W, H), (248, 240, 208, 255)), (0, 0), full)
    t = Image.new("L", (W, H), 0)
    _, dw = layout("DS", ch, 12)
    paste_text(t, "DS", (x + w - ds_w / 2 - dw / 2) * k, (sy + pad) * k, ch * k, 12)
    im.paste(Image.new("RGBA", (W, H), C["green"] + (255,)), (0, 0), t)
    return cap + cap * .15 + sh
