#!/usr/bin/env python3
"""Draws the Hub's icon and LiveArea. The icon is the 3DS UA Hub's «Вузол» mark (3ds-ua-hub
tools/art.py): flag-blue tile, yellow hub with UA, six yellow nodes. LiveArea in the design's
graphite with Manrope.

    python3 tools/make_livearea.py        (needs Pillow; run from app/)

Writes res/logo.png (168x168, in the app), res/sce_sys/icon0.png (128x128), livearea/contents/bg.png (840x500) and startup.png (280x158),
all 8-bit palette PNGs as the Vita requires.
"""
from PIL import Image, ImageDraw, ImageFont

BG, PANEL, ACCENT, YELLOW, TEXT, MUTED = "#16181D", "#1F2228", "#2F62E6", "#FFD43B", "#ECEEF2", "#A3A9B5"
FONT = "res/fonts/Manrope-ExtraBold.ttf"
FONT_REG = "res/fonts/Manrope-SemiBold.ttf"
OUT = "res/sce_sys/"


def save(img, path):
    img.convert("RGB").quantize(colors=256, method=Image.Quantize.MEDIANCUT).save(path, optimize=True)


def centered(d, box, text, font, fill):
    l, t, r, b = d.textbbox((0, 0), text, font=font)
    x = box[0] + (box[2] - box[0] - (r - l)) / 2 - l
    y = box[1] + (box[3] - box[1] - (b - t)) / 2 - t
    d.text((x, y), text, font=font, fill=fill)


FLAG_BLUE, FLAG_YELLOW, WHITE = (0x00, 0x57, 0xB7), (0xFF, 0xD5, 0x00), (0xFF, 0xFF, 0xFF)
NODES = ((50, 14), (81, 32), (81, 68), (50, 86), (19, 68), (19, 32))


def mark(size, rounded=False, ground=BG, scale=8):
    """The «Вузол» tile, as 3DS UA Hub draws it; UA in the hub."""
    s = size * scale
    im = Image.new("RGB", (s, s), ground if rounded else FLAG_BLUE)
    d = ImageDraw.Draw(im)
    if rounded:
        d.rounded_rectangle([0, 0, s - 1, s - 1], round(s * 0.26), fill=FLAG_BLUE)
    k, c = s / 100 * 0.82, s / 2

    def at(x, y):
        return c + (x - 50) * k, c + (y - 50) * k

    for x, y in NODES:
        d.line([at(50, 50), at(x, y)], fill=WHITE, width=round(4 * k))
    for x, y in NODES:
        nx, ny = at(x, y)
        r = 7 * k
        d.ellipse([nx - r, ny - r, nx + r, ny + r], fill=FLAG_YELLOW)
    r = 20 * k
    d.ellipse([c - r, c - r, c + r, c + r], fill=FLAG_YELLOW)
    centered(d, (c - r, c - r, c + r, c + r), "UA", ImageFont.truetype(FONT, round(20 * k)), FLAG_BLUE)
    return im.resize((size, size), Image.LANCZOS)


def icon():
    save(mark(128), OUT + "icon0.png")


def bg():
    """The system puts the gate over the middle (about y 120-290), so the name goes below it."""
    w, h = 840, 500
    img = Image.new("RGB", (w, h), BG)
    d = ImageDraw.Draw(img)
    d.rectangle((0, 320, w, h), fill=PANEL)
    title, sub = ImageFont.truetype(FONT, 56), ImageFont.truetype(FONT_REG, 24)
    text = "українізатори ігор для PS Vita"
    x = round((w - 100 - 26 - d.textlength(text, font=sub)) / 2)
    img.paste(mark(100, rounded=True, ground=PANEL), (x, 360))
    d.text((x + 126, 352), "UA Hub", font=title, fill=TEXT)
    d.text((x + 126, 426), text, font=sub, fill=MUTED)
    save(img, OUT + "livearea/contents/bg.png")


def startup():
    """The system draws its own start button over the bottom quarter."""
    w, h, s = 280, 158, 4
    big = Image.new("RGB", (w * s, h * s), BG)
    d = ImageDraw.Draw(big)
    font = ImageFont.truetype(FONT, 34 * s)
    x = round((w - 76 - 16 - d.textlength("UA Hub", font=font) / s) / 2)
    d.text(((x + 92) * s, 60 * s), "UA Hub", font=font, fill=TEXT, anchor="lm")
    img = big.resize((w, h), Image.LANCZOS)
    img.paste(mark(76, rounded=True), (x, 22))
    save(img, OUT + "livearea/contents/startup.png")


TEMPLATE = """<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background>
    <image>bg.png</image>
  </livearea-background>
  <gate>
    <startup-image>startup.png</startup-image>
  </gate>
</livearea>
"""

if __name__ == "__main__":
    icon()
    mark(168).save("res/logo.png")  # the in-app logo; the app rounds its corners
    bg()
    startup()
    with open(OUT + "livearea/contents/template.xml", "w") as f:
        f.write(TEMPLATE)
    print("ok")
