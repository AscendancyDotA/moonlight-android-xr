#!/usr/bin/env python3
#
# Round 11's picture sheet: the jitter numbers per depth input size as bars
# (tools/round11/ressweep.c, slow pan, what the diorama's grid moves frame to
# frame), the learned range's nearest metres for one picture per size before
# and after the multi-size training, the layouts (tools/round11/layouts.py)
# and the World page as the panel draws it.
#
#   python tools/round11/sheet.py <numbers.json> <layouts.png> <page_world.png> <out.png>
import json
import sys

from PIL import Image, ImageDraw, ImageFont


def font(size):
    for name in ("arial.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def bars(title, sizes, series, unit, w=720, h=330):
    img = Image.new("RGB", (w, h), (250, 250, 247))
    d = ImageDraw.Draw(img)
    f, fs = font(17), font(13)
    d.text((12, 8), title, fill=(0, 0, 0), font=f)
    top = max(max(v for v in s["values"] if v is not None) for s in series)
    x0, y0, plotH = 60, h - 40, h - 100
    groupW = (w - x0 - 20) / len(sizes)
    bw = groupW * 0.8 / len(series)
    for gi, size in enumerate(sizes):
        gx = x0 + gi * groupW
        d.text((gx + groupW * 0.3, y0 + 8), str(size), fill=(60, 60, 60), font=fs)
        for si, s in enumerate(series):
            v = s["values"][gi]
            if v is None:
                continue
            bh = v / top * plotH
            x = gx + groupW * 0.1 + si * bw
            d.rectangle([x, y0 - bh, x + bw - 2, y0], fill=tuple(s["color"]))
            d.text((x, y0 - bh - 15), f"{v:.2f}", fill=(40, 40, 40), font=fs)
    d.line([(x0, y0), (w - 10, y0)], fill=(0, 0, 0))
    d.text((8, y0 + 8), "short", fill=(60, 60, 60), font=fs)
    lx = x0
    for s in series:
        d.rectangle([lx, 34, lx + 12, 46], fill=tuple(s["color"]))
        d.text((lx + 16, 32), s["name"], fill=(0, 0, 0), font=fs)
        lx += 18 + d.textlength(s["name"], font=fs) + 14
    d.text((w - 60, 8), unit, fill=(60, 60, 60), font=fs)
    return img


def main():
    nums = json.load(open(sys.argv[1], encoding="utf-8"))
    a = bars("Slow pan: diorama grid tremble per depth input size (lower = calmer)",
             nums["sizes"], nums["tremble"], "mm")
    b = bars("Same picture: learned nearest distance per size (flat = size-independent)",
             nums["sizes"], nums["near"], "m")
    lay = Image.open(sys.argv[2]).convert("RGB")
    page = Image.open(sys.argv[3]).convert("RGB")
    lay = lay.resize((int(lay.width * 660 / lay.height), 660))
    page = page.resize((int(page.width * 660 / page.height), 660))
    W = max(a.width + b.width, lay.width + page.width)
    sheet = Image.new("RGB", (W, 330 + 660), (255, 255, 255))
    sheet.paste(a, (0, 0))
    sheet.paste(b, (a.width, 0))
    sheet.paste(lay, (0, 330))
    sheet.paste(page, (lay.width, 330))
    sheet.save(sys.argv[4])
    print("wrote", sys.argv[4], sheet.size)


if __name__ == "__main__":
    main()
