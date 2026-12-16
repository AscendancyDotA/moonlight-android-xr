"""Round 12 scale stability (same measures as tools/metric/stability.py): per frame median distance and nearest (2 %) of
each learned range on film clips and a Palworld clip, raw per map and through the app's 1 s range smoothing at 24
maps/s; jitter = median |d ln| per frame (%), drift = std of ln over the clip (%). Sintel sequences with GT from
eval12's sintel.jsonl: ln(median_pred / median_gt) per frame.

  /e/dev/iw3py.sh tools/round12/stab12.py <metric root> <dll> <eval12 out> name=net.pt [...]
"""
import json
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
root, dllp, evout = sys.argv[1], sys.argv[2], sys.argv[3]
NETS = sys.argv[4:]
sys.argv = [sys.argv[0], root, dllp, evout] + ["--summary"]
src = open(os.path.join(HERE, "eval12.py")).read().split("def main():")[0]
exec(src)  # NpNet, feats, learned, ...

DT, TAU = 1 / 24.0, 1.0
A = 1 - np.exp(-DT / TAU)
CLIPS = ("tos_out", "tos_in", "st_alley", "palworld")


def jit(v):
    lv = np.log(np.maximum(np.array(v), 1e-3))
    return float(100 * np.median(np.abs(np.diff(lv)))), float(100 * np.std(lv))


def main():
    nets = {}
    for a in NETS:
        n, p = a.split("=", 1)
        nets[n] = NpNet(p)  # noqa: F821
    res = {}
    lines = ["| clip | model | median m | jitter median | drift median | jitter nearest | drift nearest |",
             "|---|---|---|---|---|---|---|"]
    for c in CLIPS:
        cd = os.path.join(root, "clips", c)
        if not os.path.isdir(os.path.join(cd, "zip384")):
            continue
        names = sorted(f[:-4] for f in os.listdir(os.path.join(cd, "img")))
        for sz in ("384", "512"):
            outs = {"r11": []}
            for n in nets:
                outs[n] = []
            for nm in names:
                raw = np.load(os.path.join(cd, "zip" + sz, nm + ".npy"))
                lo0, hi0, sh0, ne0 = learned(raw)  # noqa: F821
                outs["r11"].append((lo0, hi0, sh0, ne0, raw))
                f, lo, hi = feats(raw)  # noqa: F821
                emb = np.load(os.path.join(cd, "zip" + sz, nm + "_s.npy"))
                for n, net in nets.items():
                    a, b = net(f, np.log(max(hi - lo, 1e-9)), emb)
                    outs[n].append((lo, hi, float(np.exp(a)), float(np.exp(b)), raw))
            for n, seq in outs.items():
                st = None
                raw_s, app_s = [], []
                for lo, hi, sh, ne, raw in seq:
                    v = np.array([lo, hi, np.log(sh), np.log(ne)])
                    st = v if st is None else st + A * (v - st)
                    for (l_, h_, s_, n_), lst in (((lo, hi, sh, ne), raw_s),
                                                  ((st[0], st[1], np.exp(st[2]), np.exp(st[3])), app_s)):
                        x = (raw - l_) / (h_ - l_)
                        d = x + s_
                        z = np.where(d > 1e-6, n_ * (1 + s_) / np.maximum(d, 1e-6), 1e4)
                        lst.append((float(np.median(z)), float(np.percentile(z, 2))))
                for tag, lst in (("raw", raw_s), ("app1s", app_s)):
                    jm, dm = jit([a for a, _ in lst])
                    jn, dn = jit([b for _, b in lst])
                    key = "%s_%s_%s" % (n, sz, tag)
                    res.setdefault(c, {})[key] = dict(median_m=float(np.median([a for a, _ in lst])), jit_med=jm,
                                                      drift_med=dm, jit_near=jn, drift_near=dn)
                    lines.append("| %s | %s | %.2f | %.2f | %.1f | %.2f | %.1f |" % (
                        c, key, res[c][key]["median_m"], jm, dm, jn, dn))
    # Sintel with GT, raw per map
    recs = [json.loads(line) for line in open(os.path.join(evout, "sintel.jsonl"))]
    seqs = {}
    for r in recs:
        seqs.setdefault(r["seq"], []).append(r)
    lines += ["", "| Sintel (GT) model | scale jitter %/frame | scale drift % | nearest jitter %/frame |", "|---|---|---|---|"]
    models = [k for k in recs[0] if isinstance(recs[0][k], dict)]
    for m in models:
        js, ds, jn = [], [], []
        for rs in seqs.values():
            rs = sorted(rs, key=lambda r: r["idx"])
            if len(rs) < 3 or any(m not in r for r in rs):
                continue
            ln_ = np.log([r[m]["med_p"] / r[m]["med_gt"] for r in rs])
            nn = np.log([r[m]["near_p"] / r[m]["near_gt"] for r in rs])
            js.append(100 * np.median(np.abs(np.diff(ln_))))
            ds.append(100 * np.std(ln_))
            jn.append(100 * np.median(np.abs(np.diff(nn))))
        if js:
            res.setdefault("sintel_gt", {})[m] = dict(jit=float(np.median(js)), drift=float(np.median(ds)),
                                                     jit_near=float(np.median(jn)))
            lines.append("| %s | %.2f | %.1f | %.2f |" % (m, np.median(js), np.median(ds), np.median(jn)))
    open(os.path.join(evout, "stability.md"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
    json.dump(res, open(os.path.join(evout, "stability.json"), "w"), indent=1)
    print("\n".join(lines))


main()
