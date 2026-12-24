"""preview.png: labelled contact sheet at 2x, with panel and cockpit mock-ups."""
import math

import numpy as np
from PIL import Image, ImageDraw

from gfxlib import Canvas, path, snap
from make_fonts import FONT8, FONT16
from make_panel import NAMES, PAL
from make_title import landscape

BG = (40, 56, 56)


def load(name, bg=None):
    """RGB image with index 0 replaced by bg (colour or RGB image)."""
    im = Image.open(path(name))
    a = np.array(im)
    rgb = np.array(im.convert("RGB"))
    if tuple(im.getpalette()[:3]) == (255, 0, 255):
        under = np.array(bg) if isinstance(bg, Image.Image) else np.full(rgb.shape, bg or (120, 184, 208), np.uint8)
        rgb = np.where((a > 0)[..., None], rgb, under)
    return Image.fromarray(rgb.astype(np.uint8))


def text(img, x, y, s, col=(248, 232, 184), font=FONT8, space=3):
    px = img.load()
    for ch in s:
        if ch == " ":
            x += space; continue
        g = font[ch]
        for j, i in zip(*np.nonzero(g)):
            px[int(x + i), int(y + j)] = col
        x += g.shape[1] + 1


def view():
    """Stand-in for the 3D view: the poster landscape with a runway ahead."""
    cv = Canvas(256, 192, 4)
    s = landscape(cv, horizon=96)
    s.set_airfield(0, 120, 0)
    s.fields()
    s.arect(-60, 500, -40, 40, (136, 176, 80), 30)
    s.runway(420, 20)
    return Image.fromarray(snap(cv.down()[0]))


def panel(faces, needles):
    p = load("panel.png")
    d = ImageDraw.Draw(p)
    for k, (f, n) in enumerate(zip(faces, needles)):
        ox, oy = k % 4 * 64, k // 4 * 64
        cell = p.crop((ox, oy, ox + 64, oy + 64))
        a = np.array(cell)
        y, x = np.mgrid[0:64, 0:64]
        disc = (x - 32) ** 2 + (y - 32) ** 2 <= 28.4 ** 2
        if f == "ai":
            g = (y - 32) > (x - 32) * .18 + 3
            a[disc & ~g] = (80, 152, 208); a[disc & g] = (136, 88, 48)
            a[disc & (np.abs((y - 32) - (x - 32) * .18 - 3) < .6)] = (248, 248, 240)
        cell = Image.fromarray(a)
        if f == "di":
            c = ImageDraw.Draw(cell)
            for t in range(0, 360, 30):
                r = math.radians(t - 80)
                q = lambda m: (32 + m * math.sin(r), 32 - m * math.cos(r))
                if t % 90:
                    c.line([q(22), q(26)], fill=(248, 248, 240))
                else:
                    g = FONT8["NESW"[t // 90]]
                    text(cell, round(q(21)[0] - 2), round(q(21)[1] - 3), "NESW"[t // 90], (248, 248, 240))
        p.paste(load(f"gauge_{f}.png", cell), (ox, oy))
        cx, cy = ox + 32, oy + 32
        if n is not None:
            r = math.radians(n)
            d.line([(cx - 5 * math.sin(r), cy + 5 * math.cos(r)), (cx + 21 * math.sin(r), cy - 21 * math.cos(r))], fill=(248, 136, 32), width=2)
        if f == "tc":
            d.line([(cx - 17, cy + 3), (cx + 17, cy - 3)], fill=(248, 248, 240), width=2); d.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(248, 248, 240))
            d.ellipse([cx - 2, cy + 13, cx + 3, cy + 18], fill=(16, 16, 24))
    for i, s in enumerate(("85KT", "1200", "270\x7f", "F 1")):
        text(p, 164, 137 + i * 12, s, (152, 224, 160))
    d.rectangle([226, 150, 245, 157], fill=(208, 48, 32)); d.line([226, 150, 245, 150], fill=(248, 128, 88))
    return p


def menu():
    p = load("title_bottom.png")
    text(p, 72, 34, "SELECT AIRCRAFT", (248, 232, 184), FONT16, 5)
    for i, s in enumerate(("Cessna 152", "Ikarus C42", "Chipmunk", "Pitts Special", "Glider", "Warbird")):
        if i == 1:
            ImageDraw.Draw(p).rectangle([40, 57 + i * 17, 216, 71 + i * 17], fill=(32, 80, 64))
        text(p, 48, 61 + i * 17, s, (248, 248, 232))
    return p


def build():
    W, H = 796, 1160
    im = Image.new("RGB", (W, H), BG)
    G = 8
    col = lambda i: G + i * (256 + 6)
    y = 6
    def cap(x, yy, s):
        text(im, x, yy, s)
    logo = Image.open(path("logo.png"))
    lw = 256; lg = logo.resize((lw, round(logo.height * lw / logo.width)), Image.LANCZOS)
    cap(col(0), y, "logo.png (reduced)"); im.paste(lg, (col(0), y + 22), lg)
    cap(col(1), y, "title_top.png"); im.paste(load("title_top.png"), (col(1), y + 10))
    cap(col(2), y, "title_bottom.png with sample text"); im.paste(menu(), (col(2), y + 10))
    y += 210
    cap(col(0), y, "panel.png"); im.paste(load("panel.png"), (col(0), y + 10))
    cap(col(1), y, "mock-up: ASI 120 set"); im.paste(panel(["asi120", "ai", "alt", "rpm", "tc", "di", "vsi", "g"], [227, None, 43, 45, None, None, 300, -22]), (col(1), y + 10))
    cap(col(2), y, "mock-up: ASI 200 and ASI 400"); im.paste(panel(["asi200", "asi400", "alt", "rpm", "tc", "di", "vsi", "g"], [150, 220, 200, 80, None, None, 240, 20]), (col(2), y + 10))
    y += 210
    v = view()
    for i, n in enumerate(("highwing", "canopy", "biplane", "glider", "warbird")):
        x, yy = col(i % 3), y + (i // 3) * 210
        cap(x, yy, f"cockpit_{n}.png"); im.paste(load(f"cockpit_{n}.png", v), (x, yy + 10))
    x, yy = col(2), y + 210
    cap(x, yy, "font8.png"); im.paste(load("font8.png"), (x, yy + 10))
    cap(x, yy + 64, "font16.png"); im.paste(load("font16.png"), (x, yy + 74))
    cap(x + 150, yy, "icon.png"); im.paste(load("icon.png", BG), (x + 212, yy - 2))
    im.paste(load("icon.png", BG).resize((96, 96), 0), (x + 150, yy + 28))
    cap(x, yy + 174, "rwy_digits.png")
    im.paste(load("rwy_digits.png", (96, 104, 112)), (x, yy + 184))
    y += 460
    cap(col(0), y, "gauge faces (index 0 shown blue)")
    for i, n in enumerate(("asi120", "asi200", "asi400", "alt", "vsi", "rpm", "g", "ai", "di", "tc")):
        im.paste(load(f"gauge_{n}.png"), (G + i * 66, y + 10))
    y += 82
    cap(col(0), y, "world textures")
    x = G
    for n in ("tree_broad", "tree_conifer", "bush", "house_wall", "house_white", "roof", "barn", "church"):
        im.paste(load(f"tex_{n}.png"), (x, y + 10)); x += 36
    for n in ("hangar_wall", "hangar_door", "tower"):
        im.paste(load(f"tex_{n}.png"), (x, y + 10)); x += 68
    im.paste(load("tex_cloud.png"), (G, y + 48))
    for k, n in enumerate(("runway", "grass", "roof")):
        t = load(f"tex_{n}.png")
        for i in range(192 // t.width):
            for j in range(64 // t.height):
                im.paste(t, (G + 72 + k * 198 + i * t.width, y + 48 + j * t.height))
    cap(G + 72, y + 116, "runway, grass and roof tiled")
    im = im.crop((0, 0, W, y + 130))
    im.resize((im.width * 2, im.height * 2), Image.NEAREST).save(path("preview.png"))


if __name__ == "__main__":
    build()
