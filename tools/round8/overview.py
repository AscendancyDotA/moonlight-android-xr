#!/usr/bin/env python3
# Round 8: one overview of the lab's side views, scenes across, modes down.
#   python tools/round8/overview.py <lab-dir> <out.png>
import json
import os
import sys

from PIL import Image, ImageDraw

KEEP = ["Normalized", "Fixed scale", "Learned: disparity", "Learned: cap 20 m", "Learned: real 5 cm/m",
        "Metric small: cap 20 m", "Normalized + flat 100%"]


def main():
    lab, out = sys.argv[1], sys.argv[2]
    table = json.load(open(os.path.join(lab, "table.json")))
    scenes = list(dict.fromkeys(r["scene"] for r in table))
    th = 300
    tiles = {}
    for r in table:
        if r["mode"] not in KEEP:
            continue
        im = Image.open(r["render"].replace(".png", "_side.png"))
        # The object fills the middle of the side view; crop round it
        w, h = im.size
        im = im.crop((int(w * 0.45), int(h * 0.12), int(w * 0.95), int(h * 0.88)))
        im = im.resize((int(im.width * th / im.height), th))
        tiles[(r["scene"], r["mode"])] = (im, r)
    tw = max(t[0].width for t in tiles.values())
    sheet = Image.new("RGB", (220 + tw * len(scenes), 30 + (th + 8) * len(KEEP)), (18, 18, 22))
    d = ImageDraw.Draw(sheet)
    for j, s in enumerate(scenes):
        d.text((220 + j * tw + 10, 8), s + " (side view)", fill=(240, 240, 240))
    for i, m in enumerate(KEEP):
        y = 30 + i * (th + 8)
        d.text((8, y + 10), m, fill=(240, 240, 240))
        for j, s in enumerate(scenes):
            if (s, m) not in tiles:
                d.text((220 + j * tw + 10, y + 40), "no fit (flat)", fill=(200, 120, 120))
                continue
            im, r = tiles[(s, m)]
            sheet.paste(im, (220 + j * tw, y))
            txt = "relief %.0f%% (%.1f cm)" % (r["share"] * 100, r["relief_cm"])
            if r["near_m"] > 0:
                far = "inf" if r["far_m"] <= 0 or r["far_m"] > 1e4 else "%.1f" % r["far_m"]
                txt += "  %.1f..%s m" % (r["near_m"], far)
            d.rectangle([220 + j * tw + 4, y + th - 22, 220 + j * tw + 330, y + th - 4], fill=(0, 0, 0))
            d.text((220 + j * tw + 8, y + th - 20), txt, fill=(255, 230, 120))
    sheet.save(out)
    print("wrote", out, sheet.size)


if __name__ == "__main__":
    main()
