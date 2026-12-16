"""Round 12 evaluation on the ground truth sets of tools/metric (same pictures, same metrics as eval.py, no per picture
scale): round 11's learned range (the app's C code through the lab DLL) against round 12's networks (train12.py
net.pt files) on the shipped export's maps (pred/zip384|zip512) and picture summaries (zip_summary.py, <id>_s.npy).

  /e/dev/iw3py.sh tools/round12/eval12.py <metric root> <dll> <out dir> name=net.pt [name=net.pt ...]
Writes <out>/<set>.jsonl and <out>/summary.md (+ summary.json); the study's DA3/DA2 rows come from
<root>/eval/<set>.jsonl.
"""
import ctypes
import json
import os
import sys

import numpy as np
import torch

HERE = os.path.dirname(os.path.abspath(__file__))
root, dllp, out = sys.argv[1], sys.argv[2], sys.argv[3]
nets_arg = sys.argv[4:]
sys.argv = [sys.argv[0], root, "", dllp]
src = open(os.path.join(HERE, "..", "metric", "eval.py")).read().split("for s in sets:")[0]
exec(src)  # learned(), up(), metrics(), lib

SETS = ("nyu", "diode", "kitti", "sintel")


class NpNet:
    def __init__(self, path):
        ck = torch.load(path, weights_only=False, map_location="cpu")
        self.mean, self.std = ck["mean"].astype(np.float32), ck["std"].astype(np.float32)
        sd = ck["net"]
        self.w = [sd["mlp.%d.weight" % i].numpy() for i in (0, 2, 4)]
        self.b = [sd["mlp.%d.bias" % i].numpy() for i in (0, 2, 4)]
        self.kind = ck["kind"]
        self.fov = ck["fov"]

    def __call__(self, feat, logspan, emb):
        x = np.concatenate([feat, [logspan]] + ([emb] if self.kind == "head" else [])).astype(np.float32)
        h = (x - self.mean) / self.std
        for i in range(3):
            h = self.w[i] @ h + self.b[i]
            if i < 2:
                h = h / (1 + np.exp(-np.clip(h, -60, 60)))
        return float(np.clip(h[0], -6.9, 6.9)), float(np.clip(h[1], -2.3, 6.2))


fp_ = ctypes.POINTER(ctypes.c_float)
lib.rangeFeatures.argtypes = [fp_, ctypes.c_int, fp_, fp_, fp_]  # noqa: F821


def feats(raw):
    raw = np.ascontiguousarray(raw, np.float32)
    f = np.zeros(64, np.float32)
    lo, hi = ctypes.c_float(), ctypes.c_float()  # noqa: F821
    lib.rangeFeatures(raw.ctypes.data_as(fp_), raw.size, f.ctypes.data_as(fp_), ctypes.byref(lo),  # noqa: F821
                      ctypes.byref(hi))
    return f, lo.value, hi.value


def metres(raw, shape, lo, hi, shift, near, upr=None):
    x = ((up(raw, shape) if upr is None else upr) - lo) / (hi - lo)
    d = x + shift
    return np.where(d > 1e-6, near * (1 + shift) / np.maximum(d, 1e-6), 1e4)


def main():
    nets = {}
    for a in nets_arg:
        n, p = a.split("=", 1)
        nets[n] = NpNet(p)
    os.makedirs(out, exist_ok=True)
    for s in SETS:
        sd = os.path.join(root, "sets", s)
        meta = json.load(open(os.path.join(sd, "meta.json")))
        old = {}
        op = os.path.join(root, "eval", s + ".jsonl")
        for line in open(op):
            r = json.loads(line)
            old[r["id"]] = r
        fo = open(os.path.join(out, s + ".jsonl"), "w")
        for k, id_ in enumerate(sorted(meta)):
            m = meta[id_]
            g = np.load(os.path.join(sd, "gt", id_ + ".npy")).astype(np.float32)
            cap = m["cap"]
            valid = (g > 1e-3) & (g <= cap)
            if "crop" in m:
                c = np.zeros_like(valid)
                t, b, l_, rr = m["crop"]
                c[t:b, l_:rr] = True
                valid &= c
            if valid.sum() < 100:
                continue
            gv = g[valid]
            rec = {"id": id_, "kind": m["kind"], "seq": m.get("seq"), "idx": m.get("idx")}
            for sz in ("384", "512"):
                pd = os.path.join(root, "pred", "zip" + sz, s)
                raw = np.load(os.path.join(pd, id_ + ".npy"))
                lo0, hi0, sh0, ne0 = learned(raw)  # noqa: F821
                upr = up(raw, g.shape)  # noqa: F821
                rec["r11_" + sz] = metrics(metres(raw, g.shape, lo0, hi0, sh0, ne0, upr)[valid], gv,  # noqa: F821
                                           cap)
                rec["r11_" + sz].update(shift=sh0, near=ne0)
                f, lo, hi = feats(raw)
                ls = np.log(max(hi - lo, 1e-9))
                sp = os.path.join(pd, id_ + "_s.npy")
                emb = np.load(sp) if os.path.exists(sp) else None
                for n, net in nets.items():
                    if net.kind == "head" and emb is None:
                        continue
                    a, b = net(f, ls, emb)
                    sh, ne = float(np.exp(a)), float(np.exp(b))
                    rec[n + "_" + sz] = metrics(metres(raw, g.shape, lo, hi, sh, ne, upr)[valid], gv,  # noqa: F821
                                                cap)
                    rec[n + "_" + sz].update(shift=sh, near=ne)
            for n in ("da3m", "da3m_guess", "da2L_auto"):
                if id_ in old and n in old[id_]:
                    rec[n] = old[id_][n]
            fo.write(json.dumps(rec) + "\n")
            if k % 200 == 0:
                print(s, k, len(meta), {n: round(v["absrel"], 3) for n, v in rec.items() if isinstance(v, dict)},
                      flush=True)
        fo.close()
    summarize()


def summarize():
    res = {}
    lines = []
    for s in SETS:
        recs = [json.loads(line) for line in open(os.path.join(out, s + ".jsonl"))]
        groups = {"diode": (("diode_in", "indoor"), ("diode_out", "outdoor"))}.get(s, ((s, None),))
        for gname, kind in groups:
            rs = [r for r in recs if kind is None or r["kind"] == kind]
            models = [k for k in rs[0] if isinstance(rs[0][k], dict)]
            lines.append("\n### %s (n=%d)\n" % (gname, len(rs)))
            lines.append("| model | AbsRel | δ1 | AbsRel scale-fit | nearest err (med) | nearest bias | median-dist err |"
                         " scale spread |")
            lines.append("|---|---|---|---|---|---|---|---|")
            res[gname] = {}
            for mname in models:
                v = [r[mname] for r in rs if mname in r]
                if not v:
                    continue
                ab = float(np.mean([x["absrel"] for x in v]))
                d1 = float(np.mean([x["d1"] for x in v]))
                abs_ = float(np.mean([x["absrel_s"] for x in v]))
                nr = np.array([x["near_p"] / x["near_gt"] for x in v])
                mr = np.array([x["med_p"] / x["med_gt"] for x in v])
                row = dict(absrel=ab, d1=d1, absrel_s=abs_, near_err=float(np.median(np.abs(nr - 1))),
                           near_bias=float(np.median(nr)), med_err=float(np.median(np.abs(mr - 1))),
                           spread=float(np.std(np.log(mr))))
                res[gname][mname] = row
                lines.append("| %s | %.3f | %.3f | %.3f | %.0f %% | ×%.2f | %.0f %% | %.2f |" % (
                    mname, ab, d1, abs_, 100 * row["near_err"], row["near_bias"], 100 * row["med_err"],
                    row["spread"]))
    open(os.path.join(out, "summary.md"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
    json.dump(res, open(os.path.join(out, "summary.json"), "w"), indent=1)
    print("\n".join(lines))


if __name__ == "__main__":
    if nets_arg == ["--summary"]:
        summarize()
    else:
        main()
