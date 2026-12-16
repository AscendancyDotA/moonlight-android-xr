"""Round 12 test 2: ZipDepth fine-tuned for anime (an optional depth model variant „Anime“ in the app).

Student: the shipped ZipDepth (base, fused for inference as the export is, all weights trainable), RGB 0..1 in,
affine invariant inverse depth out. Teacher: Depth Anything V2 Large relative maps (teach_da2rel.py) - the teacher
ZipDepth itself was distilled from, so the fine-tune only moves it toward DA2-L on cartoons. Data: dense frames of the
owner's anime episodes (sample_dense.py) minus the held out episodes, plus COCO photos (~30 %) so photos do not
regress. Burned in subtitles are found per frame (white text with a dark outline in the lower quarter) and, with the
file's static overlay mask (watermarks), left out of the loss.

Loss: scale and shift invariant L1 after per image median / mean absolute deviation normalisation (ZipDepth's own
SSI), on valid pixels, plus a multi scale gradient matching term (0.5) so edges stay as crisp.
Random 384x384 crops of the picture at short side 384 (ZipDepth's 384 stage), horizontal flips.

  /e/dev/iw3py.sh tools/round12/finetune_zip.py <out dir> --anime <dense dir> --teach <teacher dir>
      --photos <packs dir> [--steps 20000] [--batch 16] [--lr 2e-5] [--hold name,name,...] [--photo-share 0.3]
"""
import glob
import io
import json
import os
import random
import sys
import threading
import time
from queue import Queue

import numpy as np
import torch
import torch.nn.functional as F
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import zipembed  # noqa: E402

S = 384
HOLD_DEFAULT = ("Berserk_-_Ougon_Jidai-hen_-_Memorial_Edition_-_13", "Gintama_-_201", "Fairy_Tail_-_029",
                "Shingeki_no_Kyojin_-_54", "Pokemon_2023_-_161", "Re_Zero_kara_Hajimeru_Isekai_Seikatsu_-_85",
                "Mushoku_Tensei_III")


def arg(name, default, cast=str):
    return cast(sys.argv[sys.argv.index(name) + 1]) if name in sys.argv else default


def subtitle_mask(x):
    """x: N x 3 x H x W in 0..1 -> N x 1 x H x W bool, burned in subtitle text (white with a dark outline) in the
    lower quarter, boxed and widened."""
    y = (0.299 * x[:, 0] + 0.587 * x[:, 1] + 0.114 * x[:, 2])[:, None]
    H, W = y.shape[-2:]
    low = torch.zeros_like(y, dtype=torch.bool)
    low[..., int(H * 0.72):, :] = True
    white = y > 0.82
    dark = -F.max_pool2d(-y, 5, 1, 2) < 0.2
    cand = (white & dark & low).float()
    rows = cand.mean(3, keepdim=True) > 0.004
    cols = F.max_pool2d(cand, (H, 1)) > 0
    box = rows & cols
    # fill between the leftmost and rightmost text columns of the band, widen
    idx = torch.arange(W, device=x.device).view(1, 1, 1, W).float()
    c = cols.float()
    left = torch.where(c > 0, idx, torch.full_like(idx, 1e9)).amin(3, keepdim=True)
    right = torch.where(c > 0, idx, torch.full_like(idx, -1)).amax(3, keepdim=True)
    band = rows & (idx >= left) & (idx <= right)
    m = F.max_pool2d((band | box).float(), 17, 1, 8) > 0
    return m


def ssi_norm(d, m):
    out = []
    for i in range(d.shape[0]):
        v = d[i][m[i]]
        if v.numel() < 100:
            v = d[i].flatten()
        med = v.median()
        s = (v - med).abs().mean().clamp_min(1e-6)
        out.append((d[i] - med) / s)
    return torch.stack(out)


def loss_fn(p, t, m):
    pn, tn = ssi_norm(p, m), ssi_norm(t, m)
    mf = m.float()
    l1 = ((pn - tn).abs() * mf).sum() / mf.sum().clamp_min(1)
    g = 0.0
    diff = pn - tn
    for k in range(4):
        dx = (diff[..., :, 1:] - diff[..., :, :-1]).abs() * (mf[..., :, 1:] * mf[..., :, :-1])
        dy = (diff[..., 1:, :] - diff[..., :-1, :]).abs() * (mf[..., 1:, :] * mf[..., :-1, :])
        g = g + (dx.sum() + dy.sum()) / mf.sum().clamp_min(1)
        diff = F.avg_pool2d(diff, 2)
        mf = (F.avg_pool2d(mf, 2) > 0.99).float()
    return l1 + 0.5 * g / 4, l1


class Source:
    """(pack bytes, rows, teacher npz, static mask) per pack, loaded lazily."""

    def __init__(self, idx, teach_dir, mask_path=None):
        self.idx = idx
        self.name = os.path.basename(idx)[:-6]
        self.teach = os.path.join(teach_dir, self.name + ".npz")
        self.mask_path = mask_path

    def load(self):
        rows = [json.loads(line) for line in open(self.idx) if line.strip()]
        p = self.idx[:-6] + ".pack"
        if not os.path.exists(p):
            p = os.path.join(os.path.dirname(os.path.dirname(self.idx)), "pack", self.name + ".pack")
        blob = open(p, "rb").read()
        t = np.load(self.teach)
        mask = None
        if self.mask_path and os.path.exists(self.mask_path):
            mask = np.asarray(Image.open(self.mask_path).convert("L")) > 127
        return rows, blob, t, mask


def sample(rows, blob, t, mask, rng):
    r = rows[rng.integers(len(rows))]
    if r["id"] not in t.files:
        return None
    im = Image.open(io.BytesIO(blob[r["off"]:r["off"] + r["len"]])).convert("RGB")
    w0, h0 = im.size
    s = S / min(w0, h0)
    w, h = max(S, round(w0 * s)), max(S, round(h0 * s))
    x = np.asarray(im.resize((w, h), Image.BILINEAR), np.float32) / 255.0
    td = t[r["id"]].astype(np.float32)
    td = np.asarray(Image.fromarray(td).resize((w, h), Image.BILINEAR))
    vm = np.ones((h, w), bool)
    if mask is not None:
        # static overlays only (watermarks, logos); the lower band is left to the per frame subtitle finder
        mm = mask.copy()
        mm[int(mm.shape[0] * 0.70):] = False
        vm = ~np.asarray(Image.fromarray(mm.astype(np.uint8) * 255).resize((w, h), Image.NEAREST)).astype(bool)
    x0, y0 = rng.integers(0, w - S + 1), rng.integers(0, h - S + 1)
    x, td, vm = x[y0:y0 + S, x0:x0 + S], td[y0:y0 + S, x0:x0 + S], vm[y0:y0 + S, x0:x0 + S]
    if rng.random() < 0.5:
        x, td, vm = x[:, ::-1], td[:, ::-1], vm[:, ::-1]
    return np.ascontiguousarray(x), np.ascontiguousarray(td), np.ascontiguousarray(vm)


def loader(sources, photo_sources, photo_share, batch, q, seed):
    rng = np.random.default_rng(seed)
    cache = {}
    order = []
    while True:
        if not order:
            order = list(rng.permutation(len(sources)))
        # a few packs in memory at a time, refreshed as we go
        while len(cache) < 4 and order:
            k = order.pop()
            try:
                cache[("a", k)] = sources[k].load()
            except Exception as e:  # noqa: BLE001
                print("skip", sources[k].name, e, flush=True)
        while len([c for c in cache if c[0] == "p"]) < 2:
            k = int(rng.integers(len(photo_sources)))
            cache[("p", k)] = photo_sources[k].load()
        keys = list(cache)
        xs, ts, ms, kinds = [], [], [], []
        while len(xs) < batch:
            want_photo = rng.random() < photo_share
            pool = [c for c in keys if (c[0] == "p") == want_photo]
            c = pool[rng.integers(len(pool))]
            s = sample(*cache[c], rng)
            if s is None:
                continue
            xs.append(s[0])
            ts.append(s[1])
            ms.append(s[2])
            kinds.append(c[0])
        q.put((np.stack(xs), np.stack(ts), np.stack(ms), kinds))
        if rng.random() < 0.02:
            drop = [c for c in keys if c[0] == "a"]
            if drop:
                cache.pop(drop[rng.integers(len(drop))])
        if rng.random() < 0.01:
            drop = [c for c in keys if c[0] == "p"]
            cache.pop(drop[rng.integers(len(drop))])


def evaluate(model, sources, teach_ok, n_per, rng_seed=5):
    """SSI-MAE (aligned least squares on 2..98 % normalised teacher, as tools/anime measure.py) on held out packs."""
    rng = np.random.default_rng(rng_seed)
    errs = []
    model.eval()
    for src in sources:
        rows, blob, t, mask = src.load()
        for _ in range(n_per):
            r = rows[rng.integers(len(rows))]
            if r["id"] not in t.files:
                continue
            im = Image.open(io.BytesIO(blob[r["off"]:r["off"] + r["len"]])).convert("RGB")
            x = torch.from_numpy(zipembed.app_input(im, S)).permute(2, 0, 1)[None].cuda()
            with torch.no_grad():
                p = model(x)[0, 0].float().cpu().numpy()
            td = np.asarray(Image.fromarray(t[r["id"]].astype(np.float32)).resize(p.shape[::-1], Image.BILINEAR))
            lo, hi = np.percentile(td, 2), np.percentile(td, 98)
            tn = np.clip((td - lo) / max(hi - lo, 1e-9), 0, 1)
            sm = subtitle_mask(x)[0, 0].cpu().numpy()
            v = ~sm
            A = np.stack([p[v], np.ones(v.sum())], 1)
            a, b = np.linalg.lstsq(A, tn[v], rcond=None)[0]
            errs.append(float(np.abs(a * p[v] + b - tn[v]).mean()))
    model.train()
    return float(np.mean(errs)) if errs else float("nan")


def main():
    out = sys.argv[1]
    dense = arg("--anime", None)
    teach = arg("--teach", None)
    photos = arg("--photos", None)
    steps = arg("--steps", 20000, int)
    batch = arg("--batch", 16, int)
    lr = arg("--lr", 2e-5, float)
    share = arg("--photo-share", 0.3, float)
    hold = arg("--hold", ",".join(HOLD_DEFAULT)).split(",")
    os.makedirs(out, exist_ok=True)
    files = json.load(open(os.path.join(dense, "files.json")))
    srcs, held = [], []
    for idx in sorted(glob.glob(os.path.join(dense, "meta", "*.jsonl"))):
        fid = os.path.basename(idx)[:-6]
        if not os.path.exists(idx + ".done") or not os.path.exists(os.path.join(teach, fid + ".npz")):
            continue
        s = Source(idx, teach, os.path.join(dense, "mask", fid + ".png"))
        (held if any(h in files.get(fid, [""])[0] for h in hold) else srcs).append(s)
    psrcs = [Source(i, teach) for i in sorted(glob.glob(os.path.join(photos, "coco_*.jsonl")))
             if os.path.exists(os.path.join(teach, os.path.basename(i)[:-6] + ".npz"))]
    phold, psrcs = psrcs[-1:], psrcs[:-1]
    print("anime packs train %d held %d, photo packs train %d held %d" % (len(srcs), len(held), len(psrcs),
                                                                          len(phold)), flush=True)
    model = zipembed.load().model
    model.train()
    for p in model.parameters():
        p.requires_grad_(True)
    opt = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=1e-4)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=lr, total_steps=steps, pct_start=0.05)
    scaler = torch.amp.GradScaler()
    q = Queue(maxsize=8)
    for k in range(3):
        threading.Thread(target=loader, args=(srcs, psrcs, share, batch, q, 100 + k), daemon=True).start()
    base_a = evaluate(model, held, None, 40)
    base_p = evaluate(model, phold, None, 120)
    print("before: held anime SSI-MAE %.4f, held photos %.4f" % (base_a, base_p), flush=True)
    log = {"before": {"anime": base_a, "photo": base_p}, "steps": []}
    t0 = time.time()
    best = (base_a, 0)  # step 0 = the shipped weights
    for it in range(steps):
        xs, ts, ms, kinds = q.get()
        x = torch.from_numpy(xs).cuda().permute(0, 3, 1, 2)
        t = torch.from_numpy(ts).cuda()[:, None]
        m = torch.from_numpy(ms).cuda()[:, None] & ~subtitle_mask(x)
        with torch.autocast("cuda", dtype=torch.float16):
            p = model(x)
        loss, l1 = loss_fn(p.float(), t, m)
        opt.zero_grad(set_to_none=True)
        scaler.scale(loss).backward()
        scaler.unscale_(opt)
        torch.nn.utils.clip_grad_norm_(model.parameters(), 1.0)
        scaler.step(opt)
        scaler.update()
        sched.step()
        if it % 200 == 0:
            print("step %d loss %.4f ssi %.4f %.0f s" % (it, float(loss), float(l1), time.time() - t0), flush=True)
        if (it + 1) % 2500 == 0 or it == steps - 1:
            ea = evaluate(model, held, None, 40)
            ep = evaluate(model, phold, None, 120)
            log["steps"].append({"step": it + 1, "anime": ea, "photo": ep})
            print("eval step %d: held anime %.4f (before %.4f), held photos %.4f (before %.4f)" % (
                it + 1, ea, base_a, ep, base_p), flush=True)
            # photos may not get worse by more than 5 %
            if ep <= base_p * 1.05 and ea < best[0]:
                best = (ea, it + 1)
                torch.save(model.state_dict(), os.path.join(out, "zipdepth_anime.pt"))
            json.dump(log, open(os.path.join(out, "log.json"), "w"), indent=1)
    log["best"] = {"step": best[1], "anime": best[0]}
    json.dump(log, open(os.path.join(out, "log.json"), "w"), indent=1)
    print("kept step", best[1], flush=True)


if __name__ == "__main__":
    main()
