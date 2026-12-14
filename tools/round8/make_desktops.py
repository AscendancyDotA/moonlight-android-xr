#!/usr/bin/env python3
#
# Round 8: N random desktop and UI screens (windows, text, terminals,
# spreadsheets, icon grids, taskbars over gradient, solid or noisy
# wallpapers) for the depth range lab. A screen is a flat surface, so these
# train the learned shift towards "flat" and check the flat content detector.
#   python tools/round8/make_desktops.py <out-dir> [n] [seed]
import os
import random
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

WORDS = ("the quick brown fox jumps over lazy dog file edit view help settings window "
         "build run debug commit push merge branch status total sum average report draft "
         "inbox sent archive music video photos documents downloads desktop").split()


def font(size, mono=False):
    names = (("consola.ttf", "cour.ttf") if mono else ()) + (
        "segoeui.ttf", "arial.ttf", "C:/Windows/Fonts/segoeui.ttf", "C:/Windows/Fonts/arial.ttf",
        "DejaVuSans.ttf")
    for name in names:
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default()


def rc(r, lo=0, hi=255):
    return tuple(r.randint(lo, hi) for _ in range(3))


def wallpaper(r, w, h):
    kind = r.choice(("gradient", "solid", "noise", "photoish"))
    img = Image.new("RGB", (w, h), rc(r, 20, 200))
    d = ImageDraw.Draw(img)
    if kind == "gradient":
        a, b = rc(r), rc(r)
        for y in range(h):
            t = y / h
            d.line([(0, y), (w, y)], fill=tuple(int(a[i] * (1 - t) + b[i] * t) for i in range(3)))
    elif kind in ("noise", "photoish"):
        small = Image.effect_noise((w // 32, h // 18), 64).convert("RGB")
        small = Image.merge("RGB", [c.point(lambda v, o=r.randint(-60, 60): max(0, min(255, v + o)))
                                    for c in small.split()])
        img = small.resize((w, h), Image.BICUBIC)
        if kind == "photoish":
            img = img.filter(ImageFilter.GaussianBlur(r.uniform(2, 12)))
    return img


def text_lines(d, box, r, size, colour, mono=False):
    x0, y0, x1, y1 = box
    f = font(size, mono)
    y = y0
    while y < y1 - size:
        n = r.randint(3, 14)
        line = " ".join(r.choice(WORDS) for _ in range(n))
        if mono and r.random() < 0.5:
            line = " " * r.randint(0, 8) + line.replace(" ", "_", 2) + "();"
        d.text((x0, y), line[: max(4, (x1 - x0) // max(4, size // 2))], fill=colour, font=f)
        y += size + r.randint(4, 12)


def window(img, r, w, h):
    d = ImageDraw.Draw(img)
    ww, wh = r.randint(w // 4, int(w * 0.9)), r.randint(h // 4, int(h * 0.85))
    x0, y0 = r.randint(0, w - ww), r.randint(0, h - wh - 40)
    x1, y1 = x0 + ww, y0 + wh
    dark = r.random() < 0.35
    bg = rc(r, 10, 45) if dark else rc(r, 225, 255)
    fg = rc(r, 180, 255) if dark else rc(r, 0, 60)
    if r.random() < 0.5:
        d.rectangle([x0 + 6, y0 + 6, x1 + 6, y1 + 6], fill=(10, 10, 15))
    d.rectangle([x0, y0, x1, y1], fill=bg)
    bar = rc(r, 30, 220)
    d.rectangle([x0, y0, x1, y0 + 36], fill=bar)
    d.text((x0 + 12, y0 + 8), " ".join(r.choice(WORDS) for _ in range(3)), fill=(250, 250, 250),
           font=font(18))
    kind = r.choice(("text", "code", "sheet", "icons", "browser"))
    inner = (x0 + 14, y0 + 48, x1 - 14, y1 - 10)
    if kind in ("text", "code"):
        text_lines(d, inner, r, r.randint(11, 22), fg, mono=kind == "code")
    elif kind == "sheet":
        cw, ch = r.randint(60, 140), r.randint(18, 28)
        for yy in range(inner[1], inner[3] - ch, ch):
            for xx in range(inner[0], inner[2] - cw, cw):
                d.rectangle([xx, yy, xx + cw, yy + ch], outline=(200, 200, 200))
                if r.random() < 0.6:
                    d.text((xx + 4, yy + 3), str(r.randint(0, 99999)), fill=fg, font=font(13))
    elif kind == "icons":
        for yy in range(inner[1], inner[3] - 110, 130):
            for xx in range(inner[0], inner[2] - 100, 120):
                d.rectangle([xx, yy, xx + 80, yy + 70], fill=rc(r, 40, 240))
                d.text((xx, yy + 76), r.choice(WORDS) + ".jpg", fill=fg, font=font(13))
    else:
        d.rectangle([inner[0], inner[1], inner[2], inner[1] + 30], fill=rc(r, 200, 240))
        yy = inner[1] + 44
        while yy < inner[3] - 120:
            if r.random() < 0.3:
                pw, ph = r.randint(120, 400), r.randint(80, 220)
                d.rectangle([inner[0], yy, inner[0] + pw, yy + ph], fill=rc(r, 30, 230))
                yy += ph + 12
            else:
                text_lines(d, (inner[0], yy, inner[2], yy + 80), r, r.randint(12, 18), fg)
                yy += 90


def main():
    out = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 200
    seed = int(sys.argv[3]) if len(sys.argv) > 3 else 8
    os.makedirs(out, exist_ok=True)
    r = random.Random(seed)
    for i in range(n):
        w, h = r.choice(((1920, 1080), (2560, 1440), (1280, 720), (1600, 1000)))
        img = wallpaper(r, w, h)
        for _ in range(r.randint(0, 4)):
            window(img, r, w, h)
        d = ImageDraw.Draw(img)
        if r.random() < 0.8:
            d.rectangle([0, h - 44, w, h], fill=rc(r, 10, 60))
            for k in range(r.randint(3, 10)):
                d.rectangle([12 + k * 52, h - 38, 44 + k * 52, h - 6], fill=rc(r, 60, 250))
            d.text((w - 160, h - 32), "%02d:%02d" % (r.randint(0, 23), r.randint(0, 59)),
                   fill=(230, 230, 230), font=font(18))
        img.save(os.path.join(out, "desk_%04d.png" % i))


if __name__ == "__main__":
    main()
