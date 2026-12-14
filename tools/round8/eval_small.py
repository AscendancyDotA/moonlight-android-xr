#!/usr/bin/env python3
#
# Round 8: the metric hybrid's candidate on the learned shift's validation
# pictures. Depth Anything V2 Metric Small (indoor or outdoor by the same rule
# as the teacher) fitted to ZipDepth's map the way the app would (a robust
# line in disparity on a sparse 24 x 14 grid), scored like the network: mean
# |v - teacher| over the 64 groups of the max normalised map, and the factor
# its nearest metres are off the teacher's.
#   /e/dev/iw3py.sh tools/round8/eval_small.py <train-dir> <zip-dir> <small-dir>
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from round8_lab import robust_line  # noqa: E402

INDOOR_MEDIAN_M = 8.0


def main():
    tdir, zdir, sdir = sys.argv[1:4]
    val = {r["name"]: r for r in json.load(open(os.path.join(tdir, "val.json")))}
    recs = {r["name"]: r for r in np.load(os.path.join(tdir, "samples.npz"), allow_pickle=True)["recs"]
            if r["name"] in val}
    rows = []
    for name, r in recs.items():
        if r["kind"] == "desk" or not os.path.exists(os.path.join(sdir, name + "_NS.npy")):
            continue
        raw = np.load(os.path.join(zdir, name + ".npy")).astype(np.float32)
        n = np.load(os.path.join(sdir, name + "_NS.npy")).astype(np.float32)
        k = np.load(os.path.join(sdir, name + "_KS.npy")).astype(np.float32)
        depth = k if np.median(n) > INDOOR_MEDIAN_M else n
        h, w = raw.shape
        ys = np.linspace(0, h - 1, 14).astype(int)
        xs = np.linspace(0, w - 1, 24).astype(int)
        gx = ((raw[np.ix_(ys, xs)] - r["lo"]) / (r["hi"] - r["lo"])).ravel().astype(np.float64)
        gd = (1.0 / np.clip(depth[np.ix_(ys, xs)], 0.05, 1000)).ravel().astype(np.float64)
        a, b = robust_line(gx, gd)
        if a <= 0:
            shift, near = 1e3, 1.0 / max(gd.mean(), 1e-3)
        else:
            shift, near = max(b / a, 1e-3), 1.0 / (a + b)
        xg, tg = r["xg"], np.clip(r["tg"], 0, 1.2)

        def err(s):
            return float(np.abs(np.clip((xg + s) / (1 + s), 0, 1) - tg).mean())
        v = val[name]
        rows.append((r["kind"], err(shift), err(v["shift_net"]), abs(np.log(near / r["near"])),
                     abs(np.log(v["near_net"] / r["near"]))))
    out = {}
    for kind in ("indoor", "outdoor"):
        a = np.array([x[1:] for x in rows if x[0] == kind])
        out[kind] = {"n": len(a), "v_L1_small": float(a[:, 0].mean()), "v_L1_net": float(a[:, 1].mean()),
                     "near_factor_small": float(np.exp(np.median(a[:, 2]))),
                     "near_factor_net": float(np.exp(np.median(a[:, 3])))}
    a = np.array([x[1:] for x in rows])
    out["all"] = {"n": len(a), "v_L1_small": float(a[:, 0].mean()), "v_L1_net": float(a[:, 1].mean()),
                  "near_factor_small": float(np.exp(np.median(a[:, 2]))),
                  "near_factor_net": float(np.exp(np.median(a[:, 3])))}
    print(json.dumps(out, indent=1))
    with open(os.path.join(tdir, "eval_small.json"), "w") as f:
        json.dump(out, f, indent=1)


if __name__ == "__main__":
    main()
