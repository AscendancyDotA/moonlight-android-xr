#!/usr/bin/env python3
#
# Round 11: the learned range (round 8's MLP, tools/round8/train_rangenet.py)
# trained on ZipDepth maps at several depth input sizes at once, so the
# nearest metres and the shift it gives do not move with the size the owner
# picks. Round 8 trained on 288 short side maps only; ZipDepth's raw 2..98 %
# spread, one of the inputs, grows with the input size (the same desktop
# 0.048 at 320, 0.061 at 448), so the same picture at 512 came out 10 %
# nearer than at 384 and 35 % nearer at 576 than at 320 (tools/round11/
# ressweep.c, "near m").
#
# Validation holds out whole pictures (every size of them), and reports, per
# size and for the old network beside the new one, the error against the
# metric teacher and how far the nearest metres of one picture spread across
# the sizes.
#
#   /e/dev/iw3py.sh tools/round11/train_rangenet_multires.py <frames> <zip288,zip384,zip512>
#       <teach> <lib.dll> <out-dir> --old <round8 rangenet.pt> [--header <xr_rangenet.h>]
import json
import os
import random
import sys

import numpy as np
import torch
import torch.nn.functional as Fn

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "round8"))
import train_rangenet as tr  # noqa: E402


def resized(path, shape):
    t = np.load(path).astype(np.float32)
    if t.shape == tuple(shape):
        return t
    return Fn.interpolate(torch.from_numpy(t)[None, None], size=tuple(shape), mode="bilinear",
                          align_corners=False)[0, 0].numpy()


def sample(lib, frames, zipdir, teach, name):
    """train_rangenet.sample with the teacher resized to the map's shape in memory."""
    raw = np.load(os.path.join(zipdir, name + ".npy")).astype(np.float32)
    feat, lo, hi = tr.features(lib, raw)
    x = ((raw - lo) / (hi - lo)).ravel()
    order = np.argsort(x, kind="stable")
    groups = np.array_split(order, tr.GROUPS)
    xg = np.array([x[g].mean() for g in groups], np.float32)
    rec = {"name": name, "feat": feat, "span": hi - lo, "xg": xg, "lo": lo, "hi": hi}
    if name.startswith("desk_"):
        rec.update(kind="desk", shift=tr.DESK_SHIFT, near=tr.DESK_NEAR,
                   tg=np.ones(tr.GROUPS, np.float32), r2=1.0, teacher="flat")
        return rec
    n = resized(os.path.join(teach, name + "_N.npy"), raw.shape)
    outdoor = float(np.median(n)) > tr.INDOOR_MEDIAN_M
    depth = resized(os.path.join(teach, name + "_K.npy"), raw.shape) if outdoor else n
    disp = 1.0 / np.clip(depth, 0.05, 1000.0)
    dflat = disp.ravel()
    dg = np.array([dflat[g].mean() for g in groups], np.float32)
    inside = (xg > -0.05) & (xg < 1.05)
    a, b = tr.robust_line(xg[inside].astype(np.float64), dg[inside].astype(np.float64))
    if not (a > 0) or a + b <= 0:
        return None
    shift = float(np.clip(b / a, np.exp(tr.LOG_SHIFT[0]), np.exp(tr.LOG_SHIFT[1])))
    near = float(1.0 / (a + b))
    rec.update(kind="outdoor" if outdoor else "indoor", shift=shift, near=near,
               tg=(dg / (a + b)).astype(np.float32), teacher="K" if outdoor else "N")
    return rec


def feats_of(recs, use_span=True):
    f = np.stack([r["feat"] for r in recs]).astype(np.float32)
    if use_span:
        f = np.concatenate([f, np.log(np.array([[r["span"]] for r in recs], np.float32))], 1)
    return f


def main():
    frames, zipdirs, teach, libpath, out = sys.argv[1:6]
    zipdirs = zipdirs.split(",")
    epochs = int(sys.argv[sys.argv.index("--epochs") + 1]) if "--epochs" in sys.argv else 150
    wd = float(sys.argv[sys.argv.index("--wd") + 1]) if "--wd" in sys.argv else 0.01
    header = sys.argv[sys.argv.index("--header") + 1] if "--header" in sys.argv else None
    old_path = sys.argv[sys.argv.index("--old") + 1] if "--old" in sys.argv else None
    # How much a picture's outputs at one size are pulled toward its outputs at
    # another (0 off): the property wanted is that the size does not move them
    consist = float(sys.argv[sys.argv.index("--consist") + 1]) if "--consist" in sys.argv else 0.0
    os.makedirs(out, exist_ok=True)
    lib = tr.lib_load(libpath)
    recs = []
    for ri, zd in enumerate(zipdirs):
        cache = os.path.join(out, f"samples_{ri}.npz")
        if os.path.exists(cache):
            part = list(np.load(cache, allow_pickle=True)["recs"])
        else:
            part = []
            names = sorted(f[:-4] for f in os.listdir(zd) if f.endswith(".npy") and "_guide" not in f)
            for i, name in enumerate(names):
                if not name.startswith("desk_") and not os.path.exists(os.path.join(teach, name + "_K.npy")):
                    continue
                r = sample(lib, frames, zd, teach, name)
                if r is not None:
                    r["res"] = ri
                    part.append(r)
                if i % 1000 == 0:
                    print("samples", zd, i, len(names), flush=True)
            np.savez(cache, recs=np.array(part, dtype=object))
        recs += part
    print("samples", len(recs), {ri: sum(r["res"] == ri for r in recs) for ri in range(len(zipdirs))})

    # Whole pictures held out, at every size
    names = sorted({r["name"] for r in recs})
    random.seed(8)
    random.shuffle(names)
    val_names = set(names[:len(names) // 10])
    val = [i for i, r in enumerate(recs) if r["name"] in val_names]
    train = [i for i, r in enumerate(recs) if r["name"] not in val_names]

    feats = feats_of(recs)
    mean = feats[train].mean(0)
    std = feats[train].std(0) + 1e-4
    F = torch.tensor((feats - mean) / std)
    XG = torch.tensor(np.stack([r["xg"] for r in recs]))
    TG = torch.tensor(np.stack([r["tg"] for r in recs]))
    LN = torch.tensor(np.log([r["near"] for r in recs]).astype(np.float32))
    W = torch.tensor([3.0 if r["kind"] == "desk" else 1.0 for r in recs])
    torch.manual_seed(8)
    net = tr.Net(feats.shape[1])
    opt = torch.optim.AdamW(net.parameters(), lr=3e-3, weight_decay=wd)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs)
    trt = torch.tensor(train)
    # Each record's siblings: the same picture at the other sizes
    by_name = {}
    for i in train:
        by_name.setdefault(recs[i]["name"], []).append(i)
    rng = np.random.default_rng(11)
    for ep in range(epochs):
        sib = np.arange(len(recs))
        for idx in by_name.values():
            if len(idx) > 1:
                for i in idx:
                    others = [j for j in idx if j != i]
                    sib[i] = others[rng.integers(len(others))]
        sib = torch.tensor(sib)
        perm = trt[torch.randperm(len(trt))]
        for i in range(0, len(perm), 256):
            b = perm[i:i + 256]
            o = net(F[b])
            loss = (W[b] * (tr.v_loss(o[:, 0], XG[b], TG[b]) + 0.1 * (o[:, 1] - LN[b]).abs())).mean()
            if consist > 0:
                os_ = net(F[sib[b]])
                loss = loss + consist * ((o - os_).abs().sum(1)).mean()
            opt.zero_grad()
            loss.backward()
            opt.step()
        sched.step()
        if ep % 25 == 0 or ep == epochs - 1:
            with torch.no_grad():
                vl = tr.v_loss(net(F[torch.tensor(val)])[:, 0], XG[val], TG[val]).mean().item()
            print(f"epoch {ep} loss {loss.item():.4f} val v-L1 {vl:.4f}", flush=True)

    def evaluate(model, m, s):
        with torch.no_grad():
            o = model(torch.tensor((feats - m) / s)).numpy()
        res = {}
        for ri in range(len(zipdirs)):
            idx = np.array([i for i in val if recs[i]["res"] == ri])
            v = torch.tensor(o[idx, 0])
            res[f"v_err_size{ri}"] = float(tr.v_loss(v, XG[idx], TG[idx]).mean())
            res[f"near_factor_size{ri}"] = float(np.exp(np.median(np.abs(o[idx, 1] - LN.numpy()[idx]))))
        # The same picture across the sizes: spread of log near, as a factor
        by = {}
        for i in val:
            if recs[i]["kind"] == "desk":
                continue
            by.setdefault(recs[i]["name"], {})[recs[i]["res"]] = o[i, 1]
        spreads = [np.exp(max(d.values()) - min(d.values())) for d in by.values()
                   if len(d) == len(zipdirs)]
        ratios = {}
        for ri in range(1, len(zipdirs)):
            ratios[f"near_size{ri}_over_size0_median"] = float(np.exp(np.median(
                [d[ri] - d[0] for d in by.values() if len(d) == len(zipdirs)])))
        res["near_spread_across_sizes_median"] = float(np.median(spreads))
        res["near_spread_across_sizes_p90"] = float(np.percentile(spreads, 90))
        res.update(ratios)
        return res

    stats = {"n_train": len(train), "n_val": len(val), "sizes": zipdirs,
             "new": evaluate(net, mean, std)}
    if old_path:
        ck = torch.load(old_path, weights_only=False)
        print("old network's first input mean", float(ck["mean"][0]), "inputs", len(ck["mean"]))
        old = tr.Net(feats.shape[1])
        old.load_state_dict(ck["net"])
        stats["old"] = evaluate(old, ck["mean"], ck["std"])
    print(json.dumps(stats, indent=1))
    with open(os.path.join(out, "train_stats.json"), "w") as f:
        json.dump(stats, f, indent=1)
    torch.save({"net": net.state_dict(), "mean": mean, "std": std}, os.path.join(out, "rangenet.pt"))
    if header:
        tr.export_header(header, net, mean, std, feats.shape[1])
        print("wrote", header)


if __name__ == "__main__":
    main()
