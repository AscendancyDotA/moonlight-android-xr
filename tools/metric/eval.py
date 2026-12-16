"""True metric depth of the app's pipeline against metric models on ground truth sets.

Pipeline (iw3 venv for everything but zip.py, which runs in the WSL conversion venv like tools/round8/zip_raw.py;
<root> holds the data, e.g. E:/dev/metricdata, <dll> is tools/round8/rangelab.c + xr_depthrange.c built with zig):
  prep.py <root> nyu|diode|kitti|sintel     NYUv2 test, DIODE val, KITTI depth val selection (every 2nd), Sintel
  zip.py <repo> <root>/sets/<s>/img <root>/pred/zip384/<s> 384   (and 512)
  teach.py <root> <sets> da3m               DA3-Metric-Large (Apache-2.0), raw output, x focal/300 at evaluation
  teach_da2.py <root> <sets> da2_NL,da2_KL,da2_NS,da2_KS          DA2-Metric (Hypersim / Virtual KITTI)
  eval.py <root> <sets> <dll> [i/n]         per picture metrics, ours = ZipDepth + the learned range from the app's C
  summarize.py <root>; stability.py <root> <dll>; sheet.py <root> <dll> <out.png>; flops.py (params, GFLOPs)

True-metric evaluation of ours (ZipDepth + learned range, via the app's xr_depthrange.c) vs DA2-Metric / DA3-Metric.
  /e/dev/iw3py.sh eval.py <root> <set,set> <dll>
writes <root>/eval/<set>.jsonl (per image, per model) and prints a summary.
"""
import ctypes
import json
import os
import sys

import numpy as np
import torch
import torch.nn.functional as F

root, sets, dllp = sys.argv[1], sys.argv[2].split(","), sys.argv[3]
SHARD = [int(v) for v in sys.argv[4].split("/")] if len(sys.argv) > 4 else [0, 1]
lib = ctypes.CDLL(dllp)
fp = ctypes.POINTER(ctypes.c_float)
lib.labApply.argtypes = [fp, ctypes.c_int, ctypes.c_int, ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_float,
                         ctypes.c_float, ctypes.c_float, ctypes.c_float, ctypes.c_float, ctypes.c_float,
                         ctypes.c_float, ctypes.c_float, ctypes.c_int, ctypes.c_float, ctypes.c_float, fp, fp]
RANGE_MODE_LEARNED = 3
GUESS_FOCAL = 0.785  # x width, a 65 deg horizontal FOV, for DA3-Metric without intrinsics
INDOOR_MEDIAN_M = 8.0  # round 8's teacher rule: Hypersim, VKITTI where Hypersim's median is beyond 8 m


def learned(raw):
    """The app's learned range on one map: lo, hi, shift, nearM (fresh state = the network's own outputs)."""
    raw = np.ascontiguousarray(raw, np.float32)
    h, w = raw.shape
    out = np.zeros(h * w, np.float32)
    info = np.zeros(16, np.float32)
    lib.labApply(raw.ctypes.data_as(fp), w, h, None, RANGE_MODE_LEARNED, 0, 0.0, 1.0, 1.0, 10.0, 0.5, 10.0, 0.0,
                 1.0, 1, 0.0, 0.0, out.ctypes.data_as(fp), info.ctypes.data_as(fp))
    return float(info[1]), float(info[2]), float(info[3]), float(info[4])


def ours_metres(raw, shape):
    lo, hi, shift, near = learned(raw)
    r = up(raw, shape)
    x = (r - lo) / (hi - lo)
    d = x + shift
    z = np.where(d > 1e-6, near * (1 + shift) / np.maximum(d, 1e-6), 1e4)
    return z, dict(shift=shift, near=near, far=near * (1 + shift) / shift if shift > 1e-4 else 1e4)


def up(m, shape):
    m = np.asarray(m, np.float32)
    if m.shape == tuple(shape):
        return m
    return F.interpolate(torch.from_numpy(m)[None, None], size=tuple(shape), mode="bilinear",
                         align_corners=False)[0, 0].numpy()


def metrics(p, g, cap):
    p = np.clip(p, 1e-3, cap)
    r = {}
    r["absrel"] = float(np.mean(np.abs(p - g) / g))
    th = np.maximum(p / g, g / p)
    r["d1"] = float(np.mean(th < 1.25))
    r["rmse"] = float(np.sqrt(np.mean((p - g) ** 2)))
    s = np.median(g) / np.median(p)
    ps = np.clip(p * s, 1e-3, cap)
    r["absrel_s"] = float(np.mean(np.abs(ps - g) / g))
    r["d1_s"] = float(np.mean(np.maximum(ps / g, g / ps) < 1.25))
    # nearest object (2nd percentile over the GT-valid pixels) and the median scene distance
    r["near_gt"] = float(np.percentile(g, 2))
    r["near_p"] = float(np.percentile(p, 2))
    r["med_gt"] = float(np.median(g))
    r["med_p"] = float(np.median(p))
    return r


for s in sets:
    sd = os.path.join(root, "sets", s)
    meta = json.load(open(os.path.join(sd, "meta.json")))
    pdir = os.path.join(root, "pred")
    info3 = json.load(open(os.path.join(pdir, "da3m", s, "_info.json")))
    os.makedirs(os.path.join(root, "eval"), exist_ok=True)
    fo = open(os.path.join(root, "eval", s + ("" if SHARD[1] == 1 else ".part%d" % SHARD[0]) + ".jsonl"), "w")
    for k, id_ in enumerate(sorted(meta)[SHARD[0]::SHARD[1]]):
        m = meta[id_]
        g = np.load(os.path.join(sd, "gt", id_ + ".npy")).astype(np.float32)
        cap = m["cap"]
        valid = (g > 1e-3) & (g <= cap)
        if "crop" in m:
            c = np.zeros_like(valid)
            t, b, l, rr = m["crop"]
            c[t:b, l:rr] = True
            valid &= c
        if valid.sum() < 100:
            continue
        gv = g[valid]
        preds, extra = {}, {}
        for z in ("zip384", "zip512"):
            zp = os.path.join(pdir, z, s, id_ + ".npy")
            if os.path.exists(zp):
                preds[z], extra[z] = ours_metres(np.load(zp), g.shape)
        if "zip384" in preds:
            # ceiling of the ZipDepth shape: its map affinely fitted to the GT disparity (what a perfect range head
            # could give), least squares on the valid pixels
            raw = up(np.load(os.path.join(pdir, "zip384", s, id_ + ".npy")), g.shape)[valid]
            A = np.stack([raw, np.ones_like(raw)], 1)
            a, b = np.linalg.lstsq(A, 1.0 / gv, rcond=None)[0]
            dsp = a * up(np.load(os.path.join(pdir, "zip384", s, id_ + ".npy")), g.shape) + b
            preds["zip384_fit"] = np.where(dsp > 1e-4, 1.0 / np.maximum(dsp, 1e-4), 1e4)
        ld = lambda n: up(np.load(os.path.join(pdir, n, s, id_ + ".npy")), g.shape)  # noqa: E731
        for sz in ("L", "S"):
            n, kk = ld(f"da2_N{sz}"), ld(f"da2_K{sz}")
            preds[f"da2{sz}_auto"] = kk if float(np.median(n)) > INDOOR_MEDIAN_M else n
            preds[f"da2{sz}_N"], preds[f"da2{sz}_K"] = n, kk
        raw3 = ld("da3m")
        pw = info3[id_][0]
        preds["da3m"] = raw3 * (m["f"] * pw / g.shape[1]) / 300.0
        preds["da3m_guess"] = raw3 * (GUESS_FOCAL * pw) / 300.0
        rec = {"id": id_, "kind": m["kind"], "seq": m.get("seq"), "idx": m.get("idx"), "n": int(valid.sum())}
        for name, p in preds.items():
            rec[name] = metrics(p[valid], gv, cap)
            if name in extra:
                rec[name].update(extra[name])
        fo.write(json.dumps(rec) + "\n")
        if k % 100 == 0:
            print(s, k, len(meta), {n: round(rec[n]["absrel"], 3) for n in ("zip384", "da2L_auto", "da3m") if n in rec},
                  flush=True)
    fo.close()
