"""Round 12: the learned range against Depth Anything 3 Metric Large at a fixed field of view.

Two networks, both giving the app's (log shift, log nearest metres) for a ZipDepth map (xr_depthrange.c rangeStep):
  interim  round 8/11's MLP, 64 quantiles + log raw spread in, retrained on the DA3 teacher (no indoor/outdoor switch)
  head     the same plus the picture summary (576 means of ZipDepth's two deepest encoder maps, zipembed.py, the
           depth model's second output on the device): it sees the picture, not only the histogram

Targets: per frame and depth size, 64 equal count groups of the map's pixels in depth order (label.py; static game
overlays left out) with the teacher's mean disparity in each, in metres at the assumed horizontal FOV
(metres = DA3 canonical * focal_px / 300, focal_px = proc_w / 2 / tan(fov / 2)). The loss is the metric error the app
makes: per group |ln(predicted disparity) - ln(teacher disparity)|, predicted disparity = (x + shift) / ((1 + shift) *
near) with x the group's map value over the map's 2..98 % range - i.e. the per pixel log depth error, disparities
floored at 1/DISP_FLOOR_M. Desktop screenshots (round 8) keep their flat label (0.6 m, shift 900).
Temporal term: a frame and the frame 0.5 s later (game recordings, films) should give the same outputs
(--pair weight); size term: one frame at 288/384/512 should give the same outputs (--consist weight).

  /e/dev/iw3py.sh tools/round12/train12.py <feats dir> <out dir> --kind interim|head [--fov 60] [--epochs 60]
      [--hidden 32] [--pair 0.2] [--consist 0.05] [--wd 0.01] [--drop 0.0] [--header path] [--exclude id_prefix,...]
      [--games <games dir>] [--anime <anime dir> --anime-weight 0.1]  (leaves out the second copy of a recording and the Palworld stability clip's minute)
"""
import glob
import json
import math
import os
import sys
import time

import numpy as np
import torch
import torch.nn as nn

FEAT = 64
GROUPS = 64
EMBED = 576
LOG_SHIFT = (-6.9, 6.9)
LOG_NEAR = (-2.3, 6.2)
DISP_FLOOR_M = 200.0
DESK_SHIFT, DESK_NEAR = 900.0, 0.6


def arg(name, default, cast=str):
    return cast(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def game_drops(games_dir, windows):
    """ids to leave out: the second copy of a recording (OBS X.mp4 + X.remuxed.mp4) and frames near a stability
    clip (windows: list of (file name, t0, t1) with 60 s margins)."""
    import re
    files = json.load(open(os.path.join(games_dir, "files.json")))
    name_of = {fid: v[0] for fid, v in files.items()}
    sampled = {os.path.basename(f)[:-11] for f in glob.glob(os.path.join(games_dir, "meta", "*.jsonl.done"))}
    plain = {re.sub(r"(\.remuxed.*)?\.mp4$", "", name_of[f], flags=re.I) for f in sampled
             if f in name_of and ".remuxed" not in name_of[f]}
    drop_fid = {f for f in sampled if f in name_of and ".remuxed" in name_of[f]
                and re.sub(r"(\.remuxed.*)?\.mp4$", "", name_of[f], flags=re.I) in plain}
    drop_ids = set()
    for f in sampled:
        meta = os.path.join(games_dir, "meta", f + ".jsonl")
        for line in open(meta):
            r = json.loads(line)
            if f in drop_fid:
                drop_ids.add(r["id"])
            for fn, t0, t1 in windows:
                if r["file"] == fn and t0 - 60 <= r["t"] <= t1 + 60:
                    drop_ids.add(r["id"])
    return drop_ids, len(drop_fid)


def load(feats_dir, exclude=(), drop_ids=(), anime_fids=()):
    parts = {}
    files = sorted(f for f in glob.glob(os.path.join(feats_dir, "*.npz")) if not f.endswith(".tmp.npz"))
    for f in files:
        z = np.load(f)
        for k in z.files:
            parts.setdefault(k, []).append(z[k])
    d = {k: np.concatenate(v) for k, v in parts.items()}
    keep = ~np.isin(d["id"].astype(str), np.array(sorted(drop_ids), dtype=str)) if drop_ids else \
        np.ones(len(d["id"]), bool)
    for p in exclude:
        keep &= ~np.char.startswith(d["id"].astype(str), p)
    d = {k: v[keep] for k, v in d.items()}
    ids = d["id"].astype(str)
    src = np.where(np.char.startswith(ids, "film_"), "film",
                   np.where(np.char.startswith(ids, "coco_"), "photo",
                            np.where(np.char.startswith(ids, "desk_"), "desk", "game")))
    if anime_fids:
        src = np.where(np.isin(np.char.partition(ids, "_")[:, 0], np.array(sorted(anime_fids))), "anime", src)
    d["src"] = src
    d["group"] = np.array([i.split("_")[0] if s == "game" else ("_".join(i.split("_")[:2]) if s == "film" else i)
                           for i, s in zip(ids, src)])
    return d, len(files)


def targets(d, fov):
    """x per group, teacher metres disparity per group, and the inside weights."""
    span = (d["hi"] - d["lo"]).astype(np.float32)
    xg = (d["rawg"] - d["lo"][:, None]) / span[:, None]
    f = d["proc_w"].astype(np.float32) / 2.0 / math.tan(math.radians(fov) / 2.0)
    dgm = d["dg"] * (300.0 / np.maximum(f, 1.0))[:, None]
    desk = d["src"] == "desk"
    dgm[desk] = 1.0 / DESK_NEAR
    xg[desk & ~np.isfinite(xg).all(1)] = np.linspace(0, 1, GROUPS)
    w = (np.isfinite(xg) & np.isfinite(dgm) & (xg > -0.1) & (xg < 1.1)).astype(np.float32)
    xg = np.nan_to_num(xg, nan=0.5)
    dgm = np.maximum(np.nan_to_num(dgm, nan=1.0), 1.0 / DISP_FLOOR_M)
    return xg.astype(np.float32), dgm.astype(np.float32), w


class Net(nn.Module):
    def __init__(self, n_in, hidden, drop=0.0):
        super().__init__()
        self.drop = nn.Dropout(drop)
        self.mlp = nn.Sequential(nn.Linear(n_in, hidden), nn.SiLU(), nn.Linear(hidden, hidden), nn.SiLU(),
                                 nn.Linear(hidden, 2))

    def forward(self, f):
        return self.mlp(self.drop(f))


def metric_loss(o, xg, dgm, w):
    ls = o[:, 0].clamp(*LOG_SHIFT)
    ln = o[:, 1].clamp(*LOG_NEAR)
    s = torch.exp(ls)[:, None]
    pd = ((xg + s) / (1.0 + s)).clamp(min=1e-4) * torch.exp(-ln)[:, None]
    pd = pd.clamp(min=1.0 / DISP_FLOOR_M)
    e = (torch.log(pd) - torch.log(dgm)).abs()
    return (e * w).sum(1) / w.sum(1).clamp(min=1.0)


def inputs(d, kind):
    f = [d["feat"].astype(np.float32), np.log(np.maximum(d["hi"] - d["lo"], 1e-9)).astype(np.float32)[:, None]]
    if kind == "head":
        f.append(d["emb"].astype(np.float32))
    return np.concatenate(f, 1)


def export_header(path, net, mean, std, n_in, prefix, note):
    sd = {k: v.detach().cpu().numpy() for k, v in net.state_dict().items()}

    def arr(a):
        return "{" + ", ".join("%.8g" % float(v) for v in a) + "}"

    def mat(m):
        return "{\n    " + ",\n    ".join(arr(r) for r in m) + "\n}"

    h = sd["mlp.0.weight"].shape[0]
    with open(path, "w", newline="\n") as f:
        f.write(note)
        f.write("#define %s_IN %d\n#define %s_H %d\n" % (prefix, n_in, prefix, h))
        f.write("static const float %s_MEAN[%s_IN] = %s;\n" % (prefix, prefix, arr(mean)))
        f.write("static const float %s_STD[%s_IN] = %s;\n" % (prefix, prefix, arr(std)))
        f.write("static const float %s_W1[%s_H][%s_IN] = %s;\n" % (prefix, prefix, prefix, mat(sd["mlp.0.weight"])))
        f.write("static const float %s_B1[%s_H] = %s;\n" % (prefix, prefix, arr(sd["mlp.0.bias"])))
        f.write("static const float %s_W2[%s_H][%s_H] = %s;\n" % (prefix, prefix, prefix, mat(sd["mlp.2.weight"])))
        f.write("static const float %s_B2[%s_H] = %s;\n" % (prefix, prefix, arr(sd["mlp.2.bias"])))
        f.write("static const float %s_W3[2][%s_H] = %s;\n" % (prefix, prefix, mat(sd["mlp.4.weight"])))
        f.write("static const float %s_B3[2] = %s;\n" % (prefix, arr(sd["mlp.4.bias"])))


def main():
    feats_dir, out = sys.argv[1], sys.argv[2]
    kind = arg("--kind", "head")
    fov = arg("--fov", 60.0, float)
    epochs = arg("--epochs", 60, int)
    hidden = arg("--hidden", 32, int)
    w_pair = arg("--pair", 0.2, float)
    w_size = arg("--consist", 0.05, float)
    wd = arg("--wd", 0.01, float)
    header = arg("--header", None)
    exclude = [e for e in arg("--exclude", "", str).split(",") if e]
    os.makedirs(out, exist_ok=True)
    torch.manual_seed(12)
    t0 = time.time()
    games = arg("--games", None)
    drop_ids, ndup = (game_drops(games, [("Palworld HC 6.1.remuxed.mp4", 7200.0, 7204.0)]) if games
                      else (set(), 0))
    if games:
        print("left out:", ndup, "duplicate recordings,", len(drop_ids), "frames (duplicates + clip window)",
              flush=True)
    anime = arg("--anime", None)
    anime_fids = set(json.load(open(os.path.join(anime, "files.json")))) if anime else set()
    w_anime = arg("--anime-weight", 0.1, float)
    d, nfiles = load(feats_dir, exclude, drop_ids, anime_fids)
    n = len(d["id"])
    print("records", n, "from", nfiles, "packs in %.0f s" % (time.time() - t0), flush=True)
    main_rec = d["pair"] == 0
    has_teacher = main_rec & (np.isfinite(d["dg"]).all(1) | (d["src"] == "desk"))
    mix = {s: int(((d["src"] == s) & main_rec & (d["size"] == 1)).sum())
           for s in ("game", "film", "photo", "desk", "anime")}
    print("frames per source (one size):", mix, flush=True)

    # Validation: whole recordings / films / one in 20 photos, held out at every size and with their pairs
    groups = np.unique(d["group"])
    rng = np.random.default_rng(12)
    gsrc = {g: s for g, s in zip(d["group"], d["src"])}
    val_groups = set()
    for s, frac in (("game", 0.1), ("film", 0.17), ("photo", 0.05), ("desk", 0.1), ("anime", 0.1)):
        gs = [g for g in groups if gsrc[g] == s]
        rng.shuffle(gs)
        val_groups |= set(gs[:max(1, int(round(len(gs) * frac)))] if gs else [])
    is_val = np.array([g in val_groups for g in d["group"]])

    X = inputs(d, kind)
    tr = has_teacher & ~is_val
    mean = X[tr].mean(0)
    std = X[tr].std(0) + 1e-4
    Xn = torch.tensor((X - mean) / std)
    xg, dgm, w = targets(d, fov)
    XG, DG, W = torch.tensor(xg), torch.tensor(dgm), torch.tensor(w)
    # Cartoons have no true metric scale: their teacher metres only weigh w_anime in the metric loss, while the
    # temporal term (a frame and the frame 0.5 s later agree) counts in full
    SW = torch.tensor(np.where(d["src"] == "desk", 2.0, np.where(d["src"] == "anime", w_anime, 1.0))
                      .astype(np.float32))

    # partners: the pair frame at the same size, the same frame at another size
    key = {(i_, p, s): k for k, (i_, p, s) in enumerate(zip(d["id"], d["pair"], d["size"]))}
    pair_of = np.array([key.get((i_, 1, s), -1) for i_, s in zip(d["id"], d["size"])])
    sizes_of = {}
    for k, (i_, p, s) in enumerate(zip(d["id"], d["pair"], d["size"])):
        if p == 0:
            sizes_of.setdefault(i_, []).append(k)
    print("with a pair frame:", int(((pair_of >= 0) & tr).sum()), "of", int(tr.sum()), "training records",
          flush=True)

    dev = "cuda" if torch.cuda.is_available() else "cpu"
    net = Net(X.shape[1], hidden, arg("--drop", 0.0, float)).to(dev)
    Xn, XG, DG, W, SW = Xn.to(dev), XG.to(dev), DG.to(dev), W.to(dev), SW.to(dev)
    opt = torch.optim.AdamW(net.parameters(), lr=3e-3, weight_decay=wd)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, epochs)
    tr_idx = np.where(tr)[0]
    va_idx = np.where(has_teacher & is_val)[0]
    BS = 512
    best = (1e9, -1, None)
    for ep in range(epochs):
        net.train()
        perm = rng.permutation(tr_idx)
        sib = np.array([rng.choice(sizes_of[i_]) if i_ in sizes_of else k
                        for k, i_ in enumerate(d["id"])]) if w_size > 0 else None
        tot = 0.0
        for b0 in range(0, len(perm), BS):
            b = perm[b0:b0 + BS]
            bt = torch.tensor(b, device=dev)
            o = net(Xn[bt])
            loss = (SW[bt] * metric_loss(o, XG[bt], DG[bt], W[bt])).mean()
            if w_pair > 0:
                pb = pair_of[b]
                m = pb >= 0
                if m.any():
                    op = net(Xn[torch.tensor(pb[m], device=dev)])
                    loss = loss + w_pair * (o[torch.tensor(np.where(m)[0], device=dev)] - op).abs().sum(1).mean()
            if w_size > 0:
                ob = net(Xn[torch.tensor(sib[b], device=dev)])
                loss = loss + w_size * (o - ob).abs().sum(1).mean()
            opt.zero_grad()
            loss.backward()
            opt.step()
            tot += float(loss) * len(b)
        sched.step()
        net.eval()
        with torch.no_grad():
            vt = torch.tensor(va_idx, device=dev)
            vl = float(metric_loss(net(Xn[vt]), XG[vt], DG[vt], W[vt]).mean())
        if vl < best[0]:
            best = (vl, ep, {k: v.clone() for k, v in net.state_dict().items()})
        if ep % 5 == 0 or ep == epochs - 1:
            print("epoch %d train %.4f val log-depth L1 %.4f  (%.0f s)" % (ep, tot / len(perm), vl, time.time() - t0),
                  flush=True)
    # the held out frames pick the epoch (whole recordings / films / photos never trained on)
    net.load_state_dict(best[2])
    print("kept epoch", best[1], "val %.4f" % best[0], flush=True)

    # report: per source and size on the held out frames, and temporal / size agreement
    net.eval()
    with torch.no_grad():
        O = net(Xn).cpu().numpy()
        L = metric_loss(torch.tensor(O, device=dev), XG, DG, W).cpu().numpy()
    rep = {"kind": kind, "fov": fov, "hidden": hidden, "pair": w_pair, "consist": w_size, "n_in": int(X.shape[1]),
           "mix_frames": mix, "n_train": int(tr.sum()), "n_val": int(len(va_idx))}
    for s in ("game", "film", "photo", "desk", "anime"):
        for si in range(3):
            m = has_teacher & is_val & (d["src"] == s) & (d["size"] == si)
            if m.any():
                rep["val_%s_size%d" % (s, si)] = round(float(L[m].mean()), 4)
    m = is_val & (pair_of >= 0)
    if m.any():
        dl = np.abs(O[m] - O[pair_of[m]])
        rep["val_pair_dlognear_median_pct"] = round(100 * float(np.median(dl[:, 1])), 2)
        rep["val_pair_dlogshift_median_pct"] = round(100 * float(np.median(dl[:, 0])), 2)
    print(json.dumps(rep, indent=1), flush=True)
    json.dump(rep, open(os.path.join(out, "report.json"), "w"), indent=1)
    torch.save({"net": net.state_dict(), "mean": mean, "std": std, "kind": kind, "fov": fov, "hidden": hidden,
                "n_in": int(X.shape[1])}, os.path.join(out, "net.pt"))
    if header:
        prefix = "RANGE_NET12H" if kind == "head" else "RANGE_NET12Q"
        note = ("// Written by tools/round12/train12.py (--kind %s, FOV %.0f deg): the round 12 learned range,\n"
                "// an MLP of %d inputs (64 quantiles of ZipDepth's map over its 2..98 %% range, the log of that\n"
                "// raw spread%s) -> %d -> %d -> (log shift, log nearest metres), SiLU between, inputs\n"
                "// standardised by MEAN and STD. Distilled on the PC from Depth Anything 3 Metric Large\n"
                "// (Apache-2.0) at a %.0f degree horizontal field of view on %d frames of game recordings,\n"
                "// open films and photos; only these numbers ship.\n"
                % (kind, fov, X.shape[1], ", the 576 number picture summary" if kind == "head" else "", hidden,
                   hidden, fov, sum(mix.values())))
        export_header(header, net.cpu(), mean, std, X.shape[1], prefix, note)
        print("wrote", header)


if __name__ == "__main__":
    main()
