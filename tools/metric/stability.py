"""Frame-to-frame stability of the metric scale.
 a) real clips (no GT): per frame median distance and nearest (2 %) of each model; jitter = median |Δ ln| per frame,
    drift = std of ln over the clip. Ours raw per map and with the app's 1 s range smoothing (24 maps/s).
 b) Sintel sequences (GT): ln(median_pred / median_gt) per frame -> same two numbers, from eval/sintel.jsonl.
  /e/dev/iw3py.sh stability.py <root> <dll>
"""
import json
import os
import sys

import numpy as np

sys.argv = [sys.argv[0], sys.argv[1], "", sys.argv[2]]
HERE = os.path.dirname(os.path.abspath(__file__))
src = open(os.path.join(HERE, "eval.py")).read().split("for s in sets:")[0]
exec(src)  # learned(), up(), INDOOR_MEDIAN_M, GUESS_FOCAL

DT, TAU = 1 / 24.0, 1.0
A = 1 - np.exp(-DT / TAU)


def jit(v):
    lv = np.log(np.maximum(np.array(v), 1e-3))
    return float(100 * np.median(np.abs(np.diff(lv)))), float(100 * np.std(lv))


res = {}
for c in ("tos_out", "tos_in", "st_alley"):
    cd = os.path.join(root, "clips", c)
    names = sorted(f[:-4] for f in os.listdir(os.path.join(cd, "img")))
    series = {}
    for sz in ("384", "512"):
        st = None
        raw_s, app_s = [], []
        for n in names:
            raw = np.load(os.path.join(cd, "zip" + sz, n + ".npy"))
            lo, hi, shift, near = learned(raw)
            v = np.array([lo, hi, np.log(shift), np.log(near)])
            st = v if st is None else st + A * (v - st)
            for (l_, h_, sh, ne), lst in (((lo, hi, shift, near), raw_s),
                                          ((st[0], st[1], np.exp(st[2]), np.exp(st[3])), app_s)):
                x = (raw - l_) / (h_ - l_)
                d = x + sh
                z = np.where(d > 1e-6, ne * (1 + sh) / np.maximum(d, 1e-6), 1e4)
                lst.append((float(np.median(z)), float(np.percentile(z, 2))))
        series["zip" + sz + "_raw"] = raw_s
        series["zip" + sz + "_app1s"] = app_s
    pd = os.path.join(root, "pred")
    info3 = json.load(open(os.path.join(pd, "da3m", "clip_" + c, "_info.json")))
    for m in ("da2L_auto", "da2S_auto", "da2L_N", "da3m_guess"):
        lst = []
        for n in names:
            if m == "da3m_guess":
                z = np.load(os.path.join(pd, "da3m", "clip_" + c, n + ".npy")).astype(np.float32)
                z = z * GUESS_FOCAL * info3[n][0] / 300.0
            else:
                sz = m[3]
                nn = np.load(os.path.join(pd, f"da2_N{sz}", "clip_" + c, n + ".npy")).astype(np.float32)
                if m.endswith("_N") or float(np.median(nn)) <= INDOOR_MEDIAN_M:
                    z = nn
                else:
                    z = np.load(os.path.join(pd, f"da2_K{sz}", "clip_" + c, n + ".npy")).astype(np.float32)
            lst.append((float(np.median(z)), float(np.percentile(z, 2))))
        series[m] = lst
    res[c] = {}
    for m, lst in series.items():
        med = [a for a, _ in lst]
        nr = [b for _, b in lst]
        res[c][m] = dict(median_m=float(np.median(med)), near_m=float(np.median(nr)), med_jit=jit(med)[0],
                         med_drift=jit(med)[1], near_jit=jit(nr)[0], near_drift=jit(nr)[1])
        print(c, m, {k: round(v, 2) for k, v in res[c][m].items()}, flush=True)

# Sintel GT sequences
recs = [json.loads(line) for line in open(os.path.join(root, "eval", "sintel.jsonl"))]
seqs = {}
for r in recs:
    seqs.setdefault(r["seq"], []).append(r)
res["sintel_gt"] = {}
for m in ("zip384", "zip512", "da2L_auto", "da2S_auto", "da3m", "da3m_guess"):
    js, ds, jn = [], [], []
    for s, rs in seqs.items():
        rs = sorted(rs, key=lambda r: r["idx"])
        ratio = [r[m]["med_p"] / r[m]["med_gt"] for r in rs]
        nratio = [r[m]["near_p"] / r[m]["near_gt"] for r in rs]
        js.append(jit(ratio)[0])
        ds.append(jit(ratio)[1])
        jn.append(jit(nratio)[0])
    res["sintel_gt"][m] = dict(scale_jit=float(np.median(js)), scale_drift=float(np.median(ds)),
                               near_jit=float(np.median(jn)))
    print("sintel_gt", m, {k: round(v, 2) for k, v in res["sintel_gt"][m].items()})
json.dump(res, open(os.path.join(root, "stability.json"), "w"), indent=1)
