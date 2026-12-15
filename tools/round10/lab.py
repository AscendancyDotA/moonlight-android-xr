#!/usr/bin/env python3
#
# Round 10 desktop proof: each scene as a relief and as the camera's
# perspective, with the box anchored at the back or at the camera, drawn by
# tools/diorama/render.py (the app's own mesh, range modes and perspective
# from xr_diorama.c / xr_depthrange.c) from the left, the front and the side,
# with the numbers, and one sheet per scene plus an overview.
#
#   python tools/round10/lab.py <out-dir> <scene>=<picture>;<zipdepth raw .npy> ...
#       [--range 3,0] [--fov 60] [--ratio 6] [--box 0.6] [--cut 0.06]
#       [--variants relief_back,persp_back,persp_camera,relief_camera]
#
# The raw maps come from tools/round8/zip_raw.py (the shipped ZipDepth export
# on the CPU at the app's input shape). The box is drawn so the frustum shows.
import argparse
import json

import numpy as np
import os
import re
import subprocess
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
RENDER = os.path.join(REPO, "tools", "diorama", "render.py")

VARIANTS = {
    # label, projection, strength, anchor, size plane (0 far .. 1 nearest), screen plane
    "relief_back": ("Relief, anchor back (round 9)", 0, 1.0, 0, 0.0, 0.5),
    "relief_camera": ("Relief, anchor camera", 0, 1.0, 1, 0.0, 0.5),
    "persp_back": ("Perspective, anchor back, size Auto", 1, 1.0, 0, -1.0, 0.5),
    "persp_camera": ("Perspective, anchor camera, size Auto", 1, 1.0, 1, -1.0, 0.5),
    "persp_middle": ("Perspective, anchor middle, size Auto", 1, 1.0, 2, -1.0, 0.5),
    "persp_far": ("Perspective, anchor back, size far", 1, 1.0, 0, 0.0, 0.5),
    "persp_half": ("Perspective 50 %, anchor back, size far", 1, 0.5, 0, 0.0, 0.5),
    "persp_mid_size": ("Perspective, anchor back, size 50 %", 1, 1.0, 0, 0.5, 0.5),
    "window_back": ("Perspective, anchor back, size nearest", 1, 1.0, 0, 1.0, 0.5),
    "window_camera": ("Perspective, anchor camera, size nearest", 1, 1.0, 1, 1.0, 0.5),
}


def numbers(text):
    out = {}
    m = re.search(r"near ([\d.]+) m, far ([\d.]+) m", text)
    if m:
        out["near_m"], out["far_m"] = float(m.group(1)), float(m.group(2))
    m = re.search(r"far/near ([\d.]+).*front at ([\d.]+), gap ([\d.]+).*box back ([-\d.]+) front ([-\d.]+) "
                  r"widths, front scale ([\d.]+), back scale ([\d.]+)", text)
    if m:
        out["far_r"], out["front_r"], out["gap"] = float(m.group(1)), float(m.group(2)), float(m.group(3))
        out["box_back"], out["box_front"], out["front_scale"] = (float(m.group(4)), float(m.group(5)),
                                                                 float(m.group(6)))
        out["back_scale"] = float(m.group(7))
    m = re.search(r"share ([\d.]+)", text)
    if m:
        out["share"] = float(m.group(1))
    m = re.search(r"vertices past the cut: ([\d.]+)%", text)
    if m:
        out["cut_vertices"] = float(m.group(1))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("scenes", nargs="+")
    ap.add_argument("--range", default="3,0")
    ap.add_argument("--fov", type=float, default=60.0)
    ap.add_argument("--ratio", type=float, default=6.0)
    ap.add_argument("--box", type=float, default=0.6)
    ap.add_argument("--cut", type=float, default=0.06)
    ap.add_argument("--plane", type=float, default=None)
    ap.add_argument("--variants", default="relief_back,persp_back,persp_camera,relief_camera")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    renders = os.path.join(a.out, "renders")
    table = []
    names = []
    for spec in a.scenes:
        name, paths = spec.split("=", 1)
        pic, raw = paths.split(";")
        names.append(name)
        # The picture as the flat screen shows it from the same seat: what
        # the front view of each variant is scored against (how much of the
        # picture still reads as taken from where the viewer sits)
        flat_tag = f"{name}_flatref"
        r = subprocess.run([sys.executable, RENDER, pic, raw, renders, flat_tag, "--side", "--range", a.range,
                            "--persp", f"0,0,{a.fov},{a.ratio},0,0", "--relief", "0", "--box", "0",
                            "--back", "0", "--cut", "0"], capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write(r.stderr)
            sys.exit(1)
        flat = np.asarray(Image.open(os.path.join(renders, f"diorama_{flat_tag}_front.png")).convert("L"),
                          np.float32)
        # The room's grey is a smooth ramp: the object is where a column
        # differs from its neighbour rows' grey
        ramp = np.median(np.concatenate([flat[:, :20], flat[:, -20:]], 1), 1, keepdims=True)
        mask = np.abs(flat - ramp) > 6
        for key in a.variants.split(","):
            label, proj, strength, anchor, size, plane = VARIANTS[key]
            plane = a.plane if a.plane is not None else plane
            tag = f"{name}_{key}"
            args = [sys.executable, RENDER, pic, raw, renders, tag, "--side", "--range", a.range,
                    "--persp", f"{proj},{strength},{a.fov},{a.ratio},{anchor},{size}", "--box", str(a.box),
                    "--cut", str(a.cut), "--plane", str(plane)]
            r = subprocess.run(args, capture_output=True, text=True)
            if r.returncode != 0:
                sys.stderr.write(r.stderr)
                sys.exit(1)
            row = {"scene": name, "variant": key, "label": label, **numbers(r.stdout),
                   "render": os.path.join(renders, f"diorama_{tag}")}
            front = np.asarray(Image.open(row["render"] + "_front.png").convert("L"), np.float32)
            fa, fb = front[mask], flat[mask]
            row["front_corr"] = float(np.corrcoef(fa, fb)[0, 1])
            # How far past the placed picture the world reaches (the box's
            # widest plane over the picture), what a room has to make way for
            row["extent"] = max(row.get("back_scale", 1.0), row.get("front_scale", 1.0))
            table.append(row)
            print(json.dumps({k: v for k, v in row.items() if k != "render"}), flush=True)
    with open(os.path.join(a.out, "table.json"), "w") as f:
        json.dump(table, f, indent=1)

    rows_h = 330
    for name in names:
        rows = [r for r in table if r["scene"] == name]
        tiles = []
        for r in rows:
            views = []
            for v in ("left", "front", "side"):
                im = Image.open(r["render"] + "_" + v + ".png")
                sc = rows_h / im.height
                views.append(im.resize((int(im.width * sc), rows_h), Image.Resampling.LANCZOS))
            tiles.append((r, views))
        tw = 300 + sum(v.width for v in tiles[0][1])
        sheet = Image.new("RGB", (tw, (rows_h + 8) * len(tiles)), (18, 18, 22))
        d = ImageDraw.Draw(sheet)
        for i, (r, views) in enumerate(tiles):
            y = i * (rows_h + 8)
            txt = [name, r["label"]]
            if "near_m" in r:
                txt.append("learned scene %.1f .. %.1f m" % (r["near_m"], r["far_m"]))
            if "far_r" in r:
                txt.append("far/near %.2f, size front %.2f back %.2f" % (r["far_r"], r["front_scale"],
                                                                         r["back_scale"]))
                txt.append("box %.2f .. %.2f widths" % (r["box_back"], r["box_front"]))
                txt.append("vertices cut %.1f %%" % r.get("cut_vertices", 0))
                txt.append("front view vs flat picture: corr %.3f" % r["front_corr"])
            for k, t in enumerate(txt):
                d.text((10, y + 12 + 22 * k), t, fill=(235, 235, 235))
            x = 300
            for v in views:
                sheet.paste(v, (x, y))
                x += v.width
        path = os.path.join(a.out, f"sheet_{name}.png")
        sheet.save(path)
        print("sheet", path)

    # Before and after: the first two variants of every scene, a row each
    keys = a.variants.split(",")[:2]
    pairs = [r for n in names for r in table if r["scene"] == n and r["variant"] in keys]
    h = 300
    tiles = []
    for r in pairs:
        views = []
        for v in ("left", "front", "side"):
            im = Image.open(r["render"] + "_" + v + ".png")
            views.append(im.resize((int(im.width * h / im.height), h), Image.Resampling.LANCZOS))
        tiles.append((r, views))
    tw = 250 + sum(v.width for v in tiles[0][1])
    sheet = Image.new("RGB", (tw, (h + 6) * len(tiles)), (18, 18, 22))
    d = ImageDraw.Draw(sheet)
    for i, (r, views) in enumerate(tiles):
        y = i * (h + 6)
        d.text((10, y + 12), r["scene"], fill=(235, 235, 235))
        d.text((10, y + 34), ("BEFORE: " if r["variant"] == keys[0] else "AFTER: ") + r["label"],
               fill=(235, 235, 235))
        x = 250
        for v in views:
            sheet.paste(v, (x, y))
            x += v.width
    path = os.path.join(a.out, "before_after.png")
    sheet.save(path)
    print("sheet", path)


if __name__ == "__main__":
    main()
