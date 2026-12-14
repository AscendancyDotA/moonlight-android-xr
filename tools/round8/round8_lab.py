#!/usr/bin/env python3
#
# Round 8 desktop proof: each scene through each depth range mode with the
# app's own code (xr_depthrange.c via the lab library), the diorama drawn by
# tools/diorama/render.py from the front and from the side, and the numbers.
#
#   /e/dev/iw3py.sh tools/round8/round8_lab.py <lib.dll> <out-dir> <scene>=<png>:<zip.npy>:<guide.npy>
#       [--teach <dir>] [--small <dir>] ...
#
# The metric hybrid (an on-device metric model fitting ZipDepth's scale and
# shift) is shown with Depth Anything V2 Metric Small's map (<small>/<scene>_NS
# or _KS.npy, whichever the indoor/outdoor rule picks), fitted on a sparse grid
# of 24 x 14 points by a robust line in disparity; the teacher (Large) the same
# way as the reference.
import ctypes
import json
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
RELIEF = 0.3
WIDTH_M = 1.2
INDOOR_MEDIAN_M = 8.0

MODES = [
    # label, mode, scaleKind, fg, gain, cap, capM, knee, realCm, flat, external
    ("Normalized", 0, 0, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Max (iw3)", 1, 0, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Fixed scale", 2, 0, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Learned: disparity", 3, 0, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Learned: cap 20 m", 3, 1, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Learned: real 5 cm/m", 3, 2, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, None),
    ("Metric small: cap 20 m", 3, 1, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, "small"),
    ("Teacher L: cap 20 m", 3, 1, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 0.0, "teacher"),
    ("Normalized + flat 100%", 0, 0, 0.0, 1.0, 1.0, 20.0, 0.5, 5.0, 1.0, None),
]


def lib_load(path):
    lib = ctypes.CDLL(path)
    f = ctypes.POINTER(ctypes.c_float)
    c = ctypes.c_float
    lib.labApply.argtypes = [f, ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.c_ubyte), ctypes.c_int,
                             ctypes.c_int, c, c, c, c, c, c, c, c, ctypes.c_int, c, c, f, f]
    lib.rangeFeatures.argtypes = [f, ctypes.c_int, f, f, f]
    return lib


def robust_line(x, y):
    w = np.ones_like(x)
    a = b = 0.0
    for _ in range(10):
        A = np.stack([x, np.ones_like(x)], 1) * w[:, None]
        (a, b), *_ = np.linalg.lstsq(A, y * w, rcond=None)
        r = np.abs(y - (a * x + b))
        s = np.median(r) * 1.4826 + 1e-9
        w = 1.0 / np.maximum(1.0, r / (1.5 * s))
    return a, b


def fit_external(lib, raw, depth):
    """Shift and nearest metres from a metric map, as an on-device metric
    model would hand them over: a robust line in disparity on a sparse grid."""
    fp = ctypes.POINTER(ctypes.c_float)
    feat = np.zeros(64, np.float32)
    lo, hi = ctypes.c_float(), ctypes.c_float()
    r = np.ascontiguousarray(raw, np.float32)
    lib.rangeFeatures(r.ctypes.data_as(fp), r.size, feat.ctypes.data_as(fp), ctypes.byref(lo), ctypes.byref(hi))
    h, w = raw.shape
    ys = np.linspace(0, h - 1, 14).astype(int)
    xs = np.linspace(0, w - 1, 24).astype(int)
    gx = ((raw[np.ix_(ys, xs)] - lo.value) / (hi.value - lo.value)).ravel().astype(np.float64)
    gd = (1.0 / np.clip(depth[np.ix_(ys, xs)], 0.05, 1000)).ravel().astype(np.float64)
    a, b = robust_line(gx, gd)
    if a <= 0:
        return None
    shift = max(b / a, 1e-3)
    return shift, 1.0 / (a + b)


def pick(dirpath, scene, suffix_n, suffix_k):
    n = np.load(os.path.join(dirpath, scene + suffix_n)).astype(np.float32)
    k = np.load(os.path.join(dirpath, scene + suffix_k)).astype(np.float32)
    return (k, "outdoor") if np.median(n) > INDOOR_MEDIAN_M else (n, "indoor")


def main():
    lib = lib_load(sys.argv[1])
    out = sys.argv[2]
    teach = sys.argv[sys.argv.index("--teach") + 1] if "--teach" in sys.argv else None
    small = sys.argv[sys.argv.index("--small") + 1] if "--small" in sys.argv else None
    scenes = [a for a in sys.argv[3:] if "=" in a]
    os.makedirs(out, exist_ok=True)
    work = os.path.join(out, "maps")
    os.makedirs(work, exist_ok=True)
    table = []
    for spec in scenes:
        name, paths = spec.split("=", 1)
        png, zpath, gpath = paths.split(";")
        raw = np.load(zpath).astype(np.float32)
        guide = np.ascontiguousarray(np.load(gpath), np.uint8)
        h, w = raw.shape
        ext = {}
        truth = None
        if teach:
            d, kind = pick(teach, name, "_N.npy", "_K.npy")
            ext["teacher"] = fit_external(lib, raw, d)
            truth = (kind, float(np.percentile(d, 2)), float(np.percentile(d, 98)))
        if small:
            d, _ = pick(small, name, "_NS.npy", "_KS.npy")
            ext["small"] = fit_external(lib, raw, d)
        for label, mode, kindc, fg, gain, cap, capm, knee, realcm, flat, extn in MODES:
            if extn is not None and ext.get(extn) is None:
                continue
            es, en = ext[extn] if extn else (0.0, 0.0)
            v = np.zeros_like(raw)
            info = np.zeros(16, np.float32)
            fp = ctypes.POINTER(ctypes.c_float)
            lib.labApply(raw.ctypes.data_as(fp), w, h, guide.ctypes.data_as(ctypes.POINTER(ctypes.c_ubyte)),
                         mode, kindc, fg, gain, cap, capm, knee, realcm, flat, RELIEF * WIDTH_M, 30,
                         float(es), float(en), v.ctypes.data_as(fp), info.ctypes.data_as(fp))
            share = float(info[0])
            tag = label.split(":")[0].split(" ")[0].lower() + "_" + str(len(table))
            mpath = os.path.join(work, f"{name}_{tag}.npy")
            np.save(mpath, v)
            row = {"scene": name, "mode": label, "share": share, "relief_cm": share * RELIEF * WIDTH_M * 100,
                   "v_p2": float(np.percentile(v, 2)), "v_p98": float(np.percentile(v, 98)),
                   "near_m": float(info[4]), "far_m": float(info[5]), "span_m": float(info[7]),
                   "shift": float(info[3]), "raw_span": float(info[8]), "flat": float(info[10])}
            if truth:
                row["teacher"] = truth
            table.append(row)
            rp = subprocess.run([sys.executable, os.path.join(REPO, "tools", "diorama", "render.py"), png, mpath,
                                 os.path.join(out, "renders"), f"{name}_{tag}", "--prenorm", "--side",
                                 "--relief", "%.4f" % (RELIEF * share)], capture_output=True, text=True)
            if rp.returncode != 0:
                print(rp.stderr)
            row["render"] = os.path.join(out, "renders", f"diorama_{name}_{tag}.png")
            print(json.dumps({k: (round(v, 3) if isinstance(v, float) else v) for k, v in row.items()
                              if k != "render"}), flush=True)
    with open(os.path.join(out, "table.json"), "w") as f:
        json.dump(table, f, indent=1)
    # One sheet per scene: a row per mode, the front and side views
    for name in dict.fromkeys(r["scene"] for r in table):
        rows = [r for r in table if r["scene"] == name]
        tiles = []
        for r in rows:
            base = r["render"].replace(".png", "")
            front = Image.open(base + "_front.png")
            side = Image.open(base + "_side.png")
            sc = 330 / front.height
            front = front.resize((int(front.width * sc), 330))
            side = side.resize((int(side.width * sc), 330))
            tiles.append((r, front, side))
        tw = tiles[0][1].width + tiles[0][2].width + 360
        sheet = Image.new("RGB", (tw, 340 * len(tiles)), (18, 18, 22))
        d = ImageDraw.Draw(sheet)
        for i, (r, fr, si) in enumerate(tiles):
            y = i * 340
            txt = [r["mode"], "relief %.0f%% = %.1f cm" % (r["share"] * 100, r["relief_cm"]),
                   "map %.2f..%.2f" % (r["v_p2"], r["v_p98"])]
            if r["near_m"] > 0:
                far = "inf" if r["far_m"] <= 0 or r["far_m"] > 1e4 else "%.1f m" % r["far_m"]
                txt.append("scene %.2f m .. %s" % (r["near_m"], far))
            if r["flat"] > 0:
                txt.append("flat score %.2f" % r["flat"])
            if "teacher" in r:
                txt.append("teacher %s %.1f..%.1f m" % r["teacher"])
            for k, t in enumerate(txt):
                d.text((10, y + 12 + 22 * k), t, fill=(235, 235, 235))
            sheet.paste(fr, (360, y))
            sheet.paste(si, (360 + fr.width, y))
        sheet.save(os.path.join(out, f"sheet_{name}.png"))
        print("sheet", os.path.join(out, f"sheet_{name}.png"))


if __name__ == "__main__":
    main()
