#!/usr/bin/env python3
#
# Round 11: draws what tools/round11/layouts.c works out with the app's own
# functions: the scene's start held at each Abstand (top view, the eyes at the
# left looking right), and where the controls are for each Bedienung (side
# view of the 0 m true-size case: the eyes, the scene, the picture's plane,
# its near copy, the bar's row and the settings panel).
#
#   python tools/round11/layouts.py <layouts.txt> <out.png>
import sys

from PIL import Image, ImageDraw, ImageFont


def parse(path):
    scene, cases, ui, hand = {}, [], {}, None
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if not line:
            continue
        kind, rest = line.split(" ", 1)
        if kind == "case":
            name = rest.split(" dist=")[0][len("name="):]
            vals = dict(kv.split("=") for kv in rest[len("name=") + len(name) + 1:].split())
            vals = {k: float(v) for k, v in vals.items()}
            vals["name"] = name  # type: ignore
            cases.append(vals)
        elif kind == "scene":
            scene = {k: v for k, v in (kv.split("=") for kv in rest.split())}
        elif kind == "hand":
            hand = {k: float(v) for k, v in (kv.split("=") for kv in rest.split())}
        elif kind == "ui":
            parts = dict(kv.split("=") for kv in rest.split())
            place = int(parts.pop("place"))
            ui[place] = {k: [float(x) for x in v.split(",")] for k, v in parts.items()}
    return scene, cases, ui, hand


def font(size):
    for name in ("arial.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def main():
    scene, cases, ui, hand = parse(sys.argv[1])
    W = 1500
    rowH = 150
    f = font(16)
    fs = font(13)
    top = 60
    img = Image.new("RGB", (W, top + rowH * len(cases) + 40 + 3 * 330), (250, 250, 247))
    d = ImageDraw.Draw(img)
    d.text((20, 15), "Round 11 - Abstand: the scene's start held at the distance from the eyes "
           f"(scene: learned near {float(scene['near']):.2f} m, far {float(scene['far']):.2f} m; "
           "picture placed 2.0 m ahead, 2.4 m wide). Top view, eyes at the left.", fill=(0, 0, 0),
           font=f)
    # Top view: x across (-), z forward to the right; 0..10 m
    x0, scale = 120, 125.0
    for i, c in enumerate(cases):
        y = top + i * rowH + rowH // 2
        d.text((10, y - 30), c["name"], fill=(0, 0, 0), font=f)
        d.text((10, y - 10), f"start {c['startFromEyes']:.2f} m", fill=(40, 90, 40), font=fs)
        d.text((10, y + 8), f"width {c['width']:.2f} m", fill=(90, 90, 90), font=fs)
        # metres
        for m in range(0, 11):
            xm = x0 + m * scale
            d.line([(xm, y + 55), (xm, y + 60)], fill=(150, 150, 150))
            d.text((xm - 4, y + 60), str(m), fill=(150, 150, 150), font=fs)
        # eyes
        d.ellipse([x0 - 6, y - 6, x0 + 6, y + 6], fill=(30, 30, 30))
        # the placed picture (2 m, 2.4 m wide), grey
        px = x0 + 2.0 * scale
        d.line([(px, y - 1.2 * scale * 0.25), (px, y + 1.2 * scale * 0.25)], fill=(170, 170, 170),
               width=3)

        def zx(z):
            return x0 + (-z) * scale

        # the scene: a frustum from front (nearest) to back, widths halved
        # into the strip's height at a quarter scale so they fit
        fz, bz, az = c["front"], c["back"], c["anchor"]
        fw, bw = c["frontW"] * 0.25, c["backW"] * 0.25
        lim = rowH / 2 - 12

        def hy(v):
            return max(-lim, min(lim, v))
        poly = [(zx(fz), y - hy(fw / 2 * scale)), (zx(bz), y - hy(bw / 2 * scale)),
                (zx(bz), y + hy(bw / 2 * scale)), (zx(fz), y + hy(fw / 2 * scale))]
        d.polygon(poly, fill=(200, 220, 250), outline=(40, 80, 170))
        # the anchor's front (the start) and the distance arrow
        d.line([(zx(az), y - 40), (zx(az), y + 40)], fill=(30, 150, 30), width=3)
        d.line([(x0, y + 45), (zx(az), y + 45)], fill=(30, 150, 30), width=2)
        if c["name"].startswith("0m"):
            d.text((zx(fz) + 4, y - 50), f"nearest point at its real {float(scene['near']):.2f} m, camera at the eyes (clipped)",
                   fill=(40, 80, 170), font=fs)
    d.text((W - 520, top - 22), "grey: placed picture  blue: scene (widths x0.25)  green: start",
           fill=(60, 60, 60), font=fs)

    # Side views of the controls, the 0 m true-size scene behind them
    c0 = cases[-1]
    names = {0: "Bedienung: am Bild (as before) - bar and pointer on the picture's plane",
             1: "Bedienung: fest vor mir - near copy at 60 cm, bar under it, panel beside it",
             2: "Bedienung: an der Hand - bar row over the left hand, pointer plane as fixed"}
    sy0 = top + rowH * len(cases) + 40
    for k in range(3):
        oy = sy0 + k * 330
        d.text((20, oy), names[k], fill=(0, 0, 0), font=f)
        base = oy + 300   # floor line y = 0
        sx0, sc = 120, 125.0

        def P(z, yy):
            return (sx0 + (-z) * sc, base - yy * sc)
        d.line([P(0.2, 0), P(-10, 0)], fill=(160, 160, 160))
        # scene (side): front and back at half height scaled, centred 1.2 m
        fh, bh = c0["frontW"] * 9 / 16, c0["backW"] * 9 / 16
        poly = [P(c0["front"], 1.2 + fh / 2 * 0.25), P(c0["back"], 1.2 + bh / 2 * 0.25),
                P(c0["back"], 1.2 - bh / 2 * 0.25), P(c0["front"], 1.2 - fh / 2 * 0.25)]
        d.polygon(poly, fill=(215, 228, 250), outline=(120, 150, 210))
        # eyes
        ex, ey = P(0, 1.2)
        d.ellipse([ex - 6, ey - 6, ex + 6, ey + 6], fill=(30, 30, 30))
        u = ui[k]
        fr = u["frame"]
        # picture plane (grey) at 2 m
        d.line([P(-2.0, 1.2 - 0.675), P(-2.0, 1.2 + 0.675)], fill=(150, 150, 150), width=3)
        # pointer plane / frame
        col = (30, 150, 30) if k else (150, 150, 150)
        d.line([P(fr[2], fr[1] - fr[8] / 2), P(fr[2], fr[1] + fr[8] / 2)], fill=col, width=4)
        if k:
            # the eye's lines through the near copy to the picture: same view
            for yy in (fr[1] - fr[8] / 2, fr[1] + fr[8] / 2):
                t = -2.0 / fr[2]
                d.line([P(0, 1.2), P(-2.0, 1.2 + (yy - 1.2) * t)], fill=(170, 210, 170))
        row = u["row"]
        d.ellipse([P(row[2], row[1])[0] - 5, P(row[2], row[1])[1] - 5,
                   P(row[2], row[1])[0] + 5, P(row[2], row[1])[1] + 5], fill=(230, 130, 20))
        cog = u["cog"]
        cx, cy = P(cog[2], cog[1])
        d.rectangle([cx - 4, cy - cog[8] / 2 * sc, cx + 4, cy + cog[8] / 2 * sc],
                    outline=(170, 60, 170), width=2)
        if k == 2 and hand:
            hx, hy = P(hand["z"], hand["y"])
            d.ellipse([hx - 7, hy - 7, hx + 7, hy + 7], outline=(0, 0, 0), width=2)
            d.text((hx + 10, hy + 2), "left hand", fill=(0, 0, 0), font=fs)
        d.text((sx0 + 2.6 * sc, oy + 30),
               f"pointer plane {(-fr[2]):.2f} m, {fr[7]:.2f} m wide; bar row {(-row[2]):.2f} m "
               f"away, {row[7] * 100:.0f} cm long; panel {(-cog[2]):.2f} m",
               fill=(60, 60, 60), font=fs)
        d.text((sx0 + 2.6 * sc, oy + 48), "green: pointer plane  orange: bar row  violet: "
               "settings panel  blue: scene at 0 m true size", fill=(90, 90, 90), font=fs)
    img.save(sys.argv[2])
    print("wrote", sys.argv[2], img.size)


if __name__ == "__main__":
    main()
