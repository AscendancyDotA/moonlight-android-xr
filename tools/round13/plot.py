"""Round 13's before/after sheet: the diorama on a frozen picture over a few
depth cycles, from pulse.c's replay of the app's own code (vertex offset) and
pacing.py's GPU timeline model (how far a refresh shows it off).

  python plot.py <dir with rep_*.csv, pacing_model_c1.csv, pacing_caps.csv> <out.png>
"""
import csv
import sys

from PIL import Image, ImageDraw, ImageFont


def read(path):
    with open(path) as f:
        r = csv.DictReader(f)
        return [dict((k, float(v)) for k, v in row.items()) for row in r]


def font(size):
    for name in ("arial.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def panel(img, box, title, series, xr, yr, ylabel, vlines=(), step=False):
    d = ImageDraw.Draw(img)
    x0, y0, x1, y1 = box
    f, fs = font(15), font(12)
    d.text((x0, y0 - 22), title, fill="black", font=f)
    d.rectangle(box, outline="black")

    def X(v):
        return x0 + (v - xr[0]) / (xr[1] - xr[0]) * (x1 - x0)

    def Y(v):
        v = min(max(v, yr[0]), yr[1])
        return y1 - (v - yr[0]) / (yr[1] - yr[0]) * (y1 - y0)

    for v in vlines:
        if xr[0] <= v <= xr[1]:
            d.line([(X(v), y0), (X(v), y1)], fill=(190, 190, 190))
    for k in range(5):
        yv = yr[0] + k * (yr[1] - yr[0]) / 4
        d.line([(x0 - 4, Y(yv)), (x0, Y(yv))], fill="black")
        d.text((x0 - 46, Y(yv) - 7), f"{yv:.1f}", fill="black", font=fs)
    d.text((x0 - 46, y0 - 6 - 16), ylabel, fill="black", font=fs)
    ly = y0 + 6
    for label, xs, ys, colour in series:
        pts = []
        for i, (a, b) in enumerate(zip(xs, ys)):
            if not (xr[0] <= a <= xr[1]):
                continue
            if step and pts:
                pts.append((X(a), pts[-1][1]))
            pts.append((X(a), Y(b)))
        if len(pts) > 1:
            d.line(pts, fill=colour, width=2)
        d.line([(x1 - 330, ly + 7), (x1 - 305, ly + 7)], fill=colour, width=3)
        d.text((x1 - 300, ly), label, fill="black", font=fs)
        ly += 17


def main():
    src, out = sys.argv[1], sys.argv[2]
    W, H = 1100, 760
    img = Image.new("RGB", (W, H), "white")
    d = ImageDraw.Draw(img)
    d.text((20, 10), "Diorama on a frozen picture, a few depth cycles (20 maps/s, 90 Hz)",
           fill="black", font=font(18))
    # Replay of the app's code: offset of the vertices from their mean place
    ident_def = read(f"{src}/rep_ident_def.csv")
    ident_off = read(f"{src}/rep_ident_off.csv")
    noisy = read(f"{src}/rep_noisy_def.csv")
    t0 = ident_off[0]["t"]
    xr = (2.5, 2.8)
    adopts = [r["t"] for r in ident_off if r["adopt"] > 0]
    panel(img, (80, 75, W - 30, 300),
          "1  Replay of the app's own C (stage thread + frame loop, real ZipDepth maps): vertex "
          "offset, mm",
          [("frozen frame, defaults: 0.000 mm", [r["t"] for r in ident_def],
            [r["dev_mm"] for r in ident_def], (30, 120, 220)),
           ("frozen frame, all filters off: 0.000 mm", [r["t"] for r in ident_off],
            [r["dev_mm"] for r in ident_off], (40, 160, 60)),
           ("for scale: JPEG-noisy copies, defaults", [r["t"] for r in noisy],
            [r["dev_mm"] for r in noisy], (200, 200, 200))],
          xr, (0, 8), "mm", vlines=adopts)
    d.text((80, 305), "Same in round 12 and 13: on an identical frame nothing the diorama draws "
           "moves between maps -> the pulse is not in the data.", fill="black", font=font(13))
    m = read(f"{src}/pacing_model_c1.csv")
    caps = [float(x) for x in open(f"{src}/pacing_caps.csv").read().split()]
    xr2 = (1000, 1300)
    panel(img, (80, 380, W - 30, 540),
          "2  MODEL (not measured): GPU priority Off = round 12 - px a 1 m point is shown off",
          [("Off: refreshes that miss show the old frame", [r["t_ms"] for r in m],
            [r["off_err_px"] for r in m], (210, 50, 40))],
          xr2, (-2, 2), "px", vlines=caps, step=True)
    panel(img, (80, 580, W - 30, 720),
          "3  MODEL: Frame first = round 13 (frame preempts the model run, map taken when uploaded)",
          [("Frame first: no refresh misses", [r["t_ms"] for r in m],
            [r["first_err_px"] for r in m], (40, 160, 60))],
          xr2, (-2, 2), "px", vlines=caps, step=True)
    d.text((80, 728), "grey lines: depth updates (1) / captures (2,3); model: ZipDepth 18 ms on "
           "GPU in one command buffer, head sway 6 cm/s, TimeWarp corrects rotation only",
           fill="black", font=font(12))
    img.save(out)


if __name__ == "__main__":
    main()
