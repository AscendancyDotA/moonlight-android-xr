#!/usr/bin/env python3
#
# Round 8: trains the learned shift (iw3's da3mono_disparity idea, MIT, for
# ZipDepth) and writes app/src/main/jni/xr-renderer/xr_rangenet.h.
#
# ZipDepth gives affine invariant disparity: d_true = a * x + b for its map x
# over the map's own 2..98 % range, a and b unknown per picture. A tiny MLP
# reads 64 quantiles of x (xr_depthrange.c rangeFeatures, called here through
# the lab library so training sees exactly what the app computes) and gives
#   shift = b / a     (x at infinity is -shift: (x + shift) / (1 + shift) is
#                      the shift free disparity over its top, iw3's "max")
#   near  = 1 / (a+b) (metres at x = 1, the nearest 2 %)
# Targets come from Depth Anything V2 Metric Large (tools/round8/teacher.py):
# the Hypersim (indoor) model, or the Virtual KITTI (outdoor) one where the
# indoor one puts the median beyond INDOOR_MEDIAN_M. Per picture the teacher's
# disparity is averaged in 64 equal count groups of x and fitted with a
# robust line. Desktop screenshots (tools/round8/make_desktops.py) are a flat
# screen: an infinite shift at 0.6 m.
#
#   /e/dev/iw3py.sh tools/round8/train_rangenet.py <frames> <zip> <teach> <lib.dll> <out-dir>
#       [--hold name,name] [--epochs 400]
import ctypes
import json
import os
import random
import sys

import numpy as np
import torch
import torch.nn as nn

FEAT = 64
GROUPS = 64
HIDDEN = 32
INDOOR_MEDIAN_M = 8.0
DESK_SHIFT = 900.0
DESK_NEAR = 0.6
LOG_SHIFT = (-6.9, 6.9)


def lib_load(path):
    lib = ctypes.CDLL(path)
    f = ctypes.POINTER(ctypes.c_float)
    lib.rangeFeatures.argtypes = [f, ctypes.c_int, f, f, f]
    lib.rangeFlatScore.argtypes = [ctypes.POINTER(ctypes.c_ubyte), ctypes.c_int, ctypes.c_int]
    lib.rangeFlatScore.restype = ctypes.c_float
    lib.labNet.argtypes = [f, ctypes.c_float, f]
    return lib


def features(lib, raw):
    raw = np.ascontiguousarray(raw, np.float32)
    feat = np.zeros(FEAT, np.float32)
    lo = ctypes.c_float()
    hi = ctypes.c_float()
    fp = ctypes.POINTER(ctypes.c_float)
    lib.rangeFeatures(raw.ctypes.data_as(fp), raw.size, feat.ctypes.data_as(fp), ctypes.byref(lo),
                      ctypes.byref(hi))
    return feat, lo.value, hi.value


def robust_line(x, y, w=None):
    w = np.ones_like(x) if w is None else w
    a, b = 1.0, 0.0
    for _ in range(8):
        A = np.stack([x, np.ones_like(x)], 1) * w[:, None]
        sol, *_ = np.linalg.lstsq(A, y * w, rcond=None)
        a, b = sol
        r = np.abs(y - (a * x + b))
        s = np.median(r) * 1.4826 + 1e-9
        w = 1.0 / np.maximum(1.0, r / (1.5 * s))
    return a, b


def sample(lib, frames, zipdir, teach, name):
    raw = np.load(os.path.join(zipdir, name + ".npy")).astype(np.float32)
    feat, lo, hi = features(lib, raw)
    x = ((raw - lo) / (hi - lo)).ravel()
    order = np.argsort(x, kind="stable")
    groups = np.array_split(order, GROUPS)
    xg = np.array([x[g].mean() for g in groups], np.float32)
    rec = {"name": name, "feat": feat, "span": hi - lo, "xg": xg, "lo": lo, "hi": hi}
    if name.startswith("desk_"):
        rec.update(kind="desk", shift=DESK_SHIFT, near=DESK_NEAR, tg=np.ones(GROUPS, np.float32),
                   r2=1.0, teacher="flat")
        return rec
    n = np.load(os.path.join(teach, name + "_N.npy")).astype(np.float32)
    k = np.load(os.path.join(teach, name + "_K.npy")).astype(np.float32)
    outdoor = float(np.median(n)) > INDOOR_MEDIAN_M
    depth = k if outdoor else n
    disp = 1.0 / np.clip(depth, 0.05, 1000.0)
    dflat = disp.ravel()
    dg = np.array([dflat[g].mean() for g in groups], np.float32)
    # The fit on the groups inside the robust range (the 2 % either end are
    # where the model and the teacher disagree most about edges and sky)
    inside = (xg > -0.05) & (xg < 1.05)
    a, b = robust_line(xg[inside].astype(np.float64), dg[inside].astype(np.float64))
    pred = a * xg + b
    ss = ((dg[inside] - dg[inside].mean()) ** 2).sum() + 1e-12
    r2 = 1.0 - ((dg[inside] - pred[inside]) ** 2).sum() / ss
    if not (a > 0) or a + b <= 0:
        return None
    shift = float(np.clip(b / a, np.exp(LOG_SHIFT[0]), np.exp(LOG_SHIFT[1])))
    near = float(1.0 / (a + b))
    rec.update(kind="outdoor" if outdoor else "indoor", shift=shift, near=near,
               tg=(dg / (a + b)).astype(np.float32), r2=float(r2), teacher="K" if outdoor else "N",
               far=float(1.0 / b) if b > 0 else float("inf"),
               metric_lo=float(np.percentile(depth, 2)), metric_hi=float(np.percentile(depth, 98)))
    return rec


class Net(nn.Module):
    def __init__(self, n_in):
        super().__init__()
        self.mlp = nn.Sequential(nn.Linear(n_in, HIDDEN), nn.SiLU(), nn.Linear(HIDDEN, HIDDEN), nn.SiLU(),
                                 nn.Linear(HIDDEN, 2))

    def forward(self, f):
        return self.mlp(f)


def v_loss(log_shift, xg, tg):
    s = torch.exp(log_shift.clamp(*LOG_SHIFT))[:, None]
    v = ((xg + s) / (1 + s)).clamp(0, 1)
    return (v - tg.clamp(0, 1.2)).abs().mean(1)


def export_header(path, net, mean, std, n_in):
    sd = {k: v.detach().cpu().numpy() for k, v in net.state_dict().items()}
    w1, b1 = sd["mlp.0.weight"], sd["mlp.0.bias"]
    w2, b2 = sd["mlp.2.weight"], sd["mlp.2.bias"]
    w3, b3 = sd["mlp.4.weight"], sd["mlp.4.bias"]

    def arr(a):
        return "{" + ", ".join("%.8g" % float(v) for v in a) + "}"

    def mat(m):
        return "{\n    " + ",\n    ".join(arr(r) for r in m) + "\n}"

    with open(path, "w", newline="\n") as f:
        f.write("// Written by tools/round8/train_rangenet.py: the learned shift, an MLP of\n"
                "// %d inputs -> %d -> %d -> (log shift, log nearest metres), SiLU between,\n"
                "// inputs standardised by MEAN and STD. Trained on ZipDepth maps against\n"
                "// Depth Anything V2 Metric Large (Hypersim / Virtual KITTI 2) on the PC; only\n"
                "// these numbers ship.\n" % (n_in, HIDDEN, HIDDEN))
        f.write("#define RANGE_NET_IN %d\n#define RANGE_NET_H %d\n" % (n_in, HIDDEN))
        if n_in == FEAT + 1:
            f.write("// The last input is the log of the raw 2..98 % spread\n#define RANGE_NET_SPAN 1\n")
        f.write("static const float RANGE_NET_MEAN[RANGE_NET_IN] = %s;\n" % arr(mean))
        f.write("static const float RANGE_NET_STD[RANGE_NET_IN] = %s;\n" % arr(std))
        f.write("static const float RANGE_NET_W1[RANGE_NET_H][RANGE_NET_IN] = %s;\n" % mat(w1))
        f.write("static const float RANGE_NET_B1[RANGE_NET_H] = %s;\n" % arr(b1))
        f.write("static const float RANGE_NET_W2[RANGE_NET_H][RANGE_NET_H] = %s;\n" % mat(w2))
        f.write("static const float RANGE_NET_B2[RANGE_NET_H] = %s;\n" % arr(b2))
        f.write("static const float RANGE_NET_W3[2][RANGE_NET_H] = %s;\n" % mat(w3))
        f.write("static const float RANGE_NET_B3[2] = %s;\n" % arr(b3))


def main():
    frames, zipdir, teach, libpath, out = sys.argv[1:6]
    hold = sys.argv[sys.argv.index("--hold") + 1].split(",") if "--hold" in sys.argv else []
    epochs = int(sys.argv[sys.argv.index("--epochs") + 1]) if "--epochs" in sys.argv else 400
    header = sys.argv[sys.argv.index("--header") + 1] if "--header" in sys.argv else None
    use_span = "--span" in sys.argv
    wd = float(sys.argv[sys.argv.index("--wd") + 1]) if "--wd" in sys.argv else 1e-4
    os.makedirs(out, exist_ok=True)
    lib = lib_load(libpath)
    cache = os.path.join(out, "samples.npz")
    if os.path.exists(cache):
        recs = list(np.load(cache, allow_pickle=True)["recs"])
    else:
        recs = []
        names = sorted(f[:-4] for f in os.listdir(zipdir) if f.endswith(".npy") and "_guide" not in f)
        for i, name in enumerate(names):
            if not name.startswith("desk_") and not os.path.exists(os.path.join(teach, name + "_K.npy")):
                continue
            r = sample(lib, frames, zipdir, teach, name)
            if r is not None:
                g = np.load(os.path.join(zipdir, name + "_guide.npy"))
                r["flat"] = float(lib.rangeFlatScore(g.ctypes.data_as(ctypes.POINTER(ctypes.c_ubyte)),
                                                     g.shape[1], g.shape[0]))
                recs.append(r)
            if i % 500 == 0:
                print("samples", i, len(names), flush=True)
        np.savez(cache, recs=np.array(recs, dtype=object))
    recs = [r for r in recs if r["name"] not in hold]
    print("samples", len(recs), {k: sum(r["kind"] == k for r in recs) for k in ("desk", "indoor", "outdoor")})

    stats = {}
    spans = np.array([r["span"] for r in recs if r["kind"] != "desk"])
    stats["raw_span_median"] = float(np.median(spans))
    stats["raw_span_desk_median"] = float(np.median([r["span"] for r in recs if r["kind"] == "desk"]))
    stats["fit_r2_median"] = float(np.median([r["r2"] for r in recs if r["kind"] != "desk"]))
    # Does the raw spread say anything about the real depth (Fixed scale's
    # premise)? Spearman of raw span with the teacher's 2..98 % depth range
    real = [(r["span"], r["metric_hi"] - r["metric_lo"], r["metric_hi"] / max(r["metric_lo"], 0.05))
            for r in recs if r["kind"] != "desk"]
    real = np.array(real)

    def spearman(a, b):
        ra = np.argsort(np.argsort(a))
        rb = np.argsort(np.argsort(b))
        return float(np.corrcoef(ra, rb)[0, 1])
    stats["spearman_rawspan_vs_metric_range"] = spearman(real[:, 0], real[:, 1])
    stats["spearman_rawspan_vs_far_over_near"] = spearman(real[:, 0], real[:, 2])
    # Flat content score on desktops and on everything else
    fd = np.array([r["flat"] for r in recs if r["kind"] == "desk"])
    fo = np.array([r["flat"] for r in recs if r["kind"] != "desk"])
    stats["flat_desk_mean"] = float(fd.mean())
    stats["flat_desk_over_half"] = float((fd > 0.5).mean())
    stats["flat_other_over_half"] = float((fo > 0.5).mean())
    stats["flat_other_mean"] = float(fo.mean())

    random.seed(8)
    idx = list(range(len(recs)))
    random.shuffle(idx)
    nval = len(idx) // 10
    val, train = idx[:nval], idx[nval:]

    feats = np.stack([r["feat"] for r in recs]).astype(np.float32)
    if use_span:
        # The raw 2..98 % spread, in logs, as a 65th input: ZipDepth's own
        # scale does say something about the scene (Spearman above)
        feats = np.concatenate([feats, np.log(np.array([[r["span"]] for r in recs], np.float32))], 1)
    mean = feats[train].mean(0)
    std = feats[train].std(0) + 1e-4
    F = torch.tensor((feats - mean) / std)
    XG = torch.tensor(np.stack([r["xg"] for r in recs]))
    TG = torch.tensor(np.stack([r["tg"] for r in recs]))
    LN = torch.tensor(np.log([r["near"] for r in recs]).astype(np.float32))
    LS = torch.tensor(np.log([r["shift"] for r in recs]).astype(np.float32))
    W = torch.tensor([3.0 if r["kind"] == "desk" else 1.0 for r in recs])

    torch.manual_seed(8)
    net = Net(feats.shape[1])
    opt = torch.optim.AdamW(net.parameters(), lr=3e-3, weight_decay=wd)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs)
    tr = torch.tensor(train)
    for ep in range(epochs):
        perm = tr[torch.randperm(len(tr))]
        for i in range(0, len(perm), 256):
            b = perm[i:i + 256]
            o = net(F[b])
            loss = (W[b] * (v_loss(o[:, 0], XG[b], TG[b]) + 0.1 * (o[:, 1] - LN[b]).abs())).mean()
            opt.zero_grad()
            loss.backward()
            opt.step()
        sched.step()
        if ep % 100 == 0 or ep == epochs - 1:
            with torch.no_grad():
                o = net(F[torch.tensor(val)])
                vl = v_loss(o[:, 0], XG[val], TG[val]).mean().item()
            print(f"epoch {ep} loss {loss.item():.4f} val v-L1 {vl:.4f}", flush=True)

    # The baselines on the validation set, as mean |v - teacher| over the
    # groups: Normalized (v = x), Max on raw (v = raw / hi), one constant
    # shift (the training median), the network, and the per picture best
    with torch.no_grad():
        o = net(F).numpy()
    vi = np.array(val)
    xg, tg = XG.numpy()[vi], TG.numpy()[vi].clip(0, 1.2)
    kinds = np.array([recs[i]["kind"] for i in vi])

    def err(v):
        return np.abs(v.clip(0, 1) - tg).mean(1)

    res = {}
    const = float(np.median(LS.numpy()[train]))
    lo_hi = np.array([(recs[i]["lo"], recs[i]["hi"]) for i in vi])
    cand = {
        "normalized": xg,
        "max_raw": (lo_hi[:, :1] + xg * (lo_hi[:, 1:] - lo_hi[:, :1])) / lo_hi[:, 1:],
        "const_shift": (xg + np.exp(const)) / (1 + np.exp(const)),
        "learned": (xg + np.exp(o[vi, 0:1].clip(*LOG_SHIFT))) / (1 + np.exp(o[vi, 0:1].clip(*LOG_SHIFT))),
        "oracle": (xg + np.exp(LS.numpy()[vi, None])) / (1 + np.exp(LS.numpy()[vi, None])),
    }
    for k, v in cand.items():
        if v is None:
            continue
        e = err(v)
        res[k] = {kk: float(e[kinds == kk].mean()) for kk in ("indoor", "outdoor", "desk")}
        res[k]["all"] = float(e.mean())
    ln_err = np.abs(o[vi, 1] - LN.numpy()[vi])
    res["near_metres_median_factor"] = {kk: float(np.exp(np.median(ln_err[kinds == kk])))
                                        for kk in ("indoor", "outdoor", "desk")}
    stats["val"] = res
    stats["const_log_shift"] = const
    stats["n_train"] = len(train)
    stats["n_val"] = len(val)
    print(json.dumps(stats, indent=1))
    with open(os.path.join(out, "train_stats.json"), "w") as f:
        json.dump(stats, f, indent=1)
    torch.save({"net": net.state_dict(), "mean": mean, "std": std}, os.path.join(out, "rangenet.pt"))
    # The validation pictures with the network's and the teacher's fit, so
    # another source (an on-device metric model) can be scored on the same
    with open(os.path.join(out, "val.json"), "w") as f:
        json.dump([{"name": recs[i]["name"], "kind": recs[i]["kind"], "shift_t": recs[i]["shift"],
                    "near_t": recs[i]["near"], "shift_net": float(np.exp(o[i, 0])),
                    "near_net": float(np.exp(o[i, 1]))} for i in val], f)
    if header:
        export_header(header, net, mean, std, feats.shape[1])
        print("wrote", header)


if __name__ == "__main__":
    main()
