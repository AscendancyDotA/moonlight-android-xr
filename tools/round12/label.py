"""Round 12 labels: every packed training frame through Depth Anything 3 Metric Large (the teacher) and ZipDepth at the
app's three common depth sizes (short side 288, 384, 512), kept as compact records (no maps):

  per frame and size: the app's 64 quantile features of ZipDepth's map and its 2..98 % ends (xr_depthrange.c
  rangeFeatures through the lab library, exactly what the app computes), the 576 number picture summary
  (zipembed.py), and for the loss 64 equal count groups of the map's pixels in depth order (static overlay pixels
  of a game recording left out): the mean raw value of each group and the mean teacher disparity in DA3's canonical
  units (metres = canonical * focal_px / 300, so any field of view is a factor at training time).
  Pair frames (0.5 s later) get the ZipDepth parts only, for the temporal term.

  /e/dev/iw3py.sh tools/round12/label.py <out dir> <lib.dll> <pack index> [<pack index> ...] [--watch <games dir>]
A pack index is a .jsonl next to its .pack (games: <games>/meta/<fid>.jsonl with <games>/pack/<fid>.pack and
<games>/mask/<fid>.png). --watch <games dir> [--packs <dir>] keeps polling the games dir for finished files and the
packs dir for finished packs (index written last) until <out>/STOP exists.
Writes <out>/<pack name>.npz.
"""
import ctypes
import glob
import io
import json
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import torch
import torch.nn.functional as F
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import zipembed  # noqa: E402

SIZES = (288, 384, 512)
GROUPS = 64
FEAT = 64


def lib_load(path):
    lib = ctypes.CDLL(path)
    fp = ctypes.POINTER(ctypes.c_float)
    lib.rangeFeatures.argtypes = [fp, ctypes.c_int, fp, fp, fp]
    return lib


def features(lib, raw):
    raw = np.ascontiguousarray(raw, np.float32)
    feat = np.zeros(FEAT, np.float32)
    lo, hi = ctypes.c_float(), ctypes.c_float()
    fp = ctypes.POINTER(ctypes.c_float)
    lib.rangeFeatures(raw.ctypes.data_as(fp), raw.size, feat.ctypes.data_as(fp), ctypes.byref(lo), ctypes.byref(hi))
    return feat, lo.value, hi.value


def groups(raw, disp, valid):
    """64 equal count groups of the valid pixels in raw order: mean raw, mean disp (torch, on the GPU)."""
    r = raw[valid]
    n = r.numel()
    if n < GROUPS * 4:
        return None, None
    order = torch.argsort(r)
    rs = r[order]
    ds = disp[valid][order]
    b = torch.linspace(0, n, GROUPS + 1, device=r.device).round().long()
    cr = torch.cat([rs.new_zeros(1), rs.double().cumsum(0)])
    cd = torch.cat([ds.new_zeros(1), ds.double().cumsum(0)])
    cnt = (b[1:] - b[:-1]).double()
    return ((cr[b[1:]] - cr[b[:-1]]) / cnt).float(), ((cd[b[1:]] - cd[b[:-1]]) / cnt).float()


class Teacher:
    def __init__(self):
        sys.path.insert(0, "E:/dev/nunif-lab")
        import teach_da3  # noqa: F401  (same folder)
        self.mod = teach_da3
        self.model = teach_da3.load_da3m()
        self.mean = torch.tensor([0.485, 0.456, 0.406]).reshape(1, 3, 1, 1).cuda()
        self.std = torch.tensor([0.229, 0.224, 0.225]).reshape(1, 3, 1, 1).cuda()

    def __call__(self, img):
        """img: 1x3xHxW float 0..1 on the GPU."""
        nw, nh = self.mod.proc_size(img.shape[3], img.shape[2])
        x = F.interpolate(img, size=(nh, nw), mode="bicubic", align_corners=False, antialias=True).clamp(0, 1)
        x = ((x - self.mean) / self.std).unsqueeze(1)
        with torch.inference_mode(), torch.autocast(device_type="cuda", dtype=torch.float16):
            z = self.model(x)["depth"]
        return z.reshape(nh, nw).float(), nw


def label_pack(index, out, lib, zmodel, teacher, mask_path=None):
    name = os.path.splitext(os.path.basename(index))[0]
    dst = os.path.join(out, name + ".npz")
    if os.path.exists(dst):
        return 0
    pack = index[:-6] + ".pack"
    if not os.path.exists(pack):
        pack = os.path.join(os.path.dirname(os.path.dirname(index)), "pack", name + ".pack")
    rows = [json.loads(line) for line in open(index) if line.strip()]
    blob = open(pack, "rb").read()
    mask = None
    if mask_path and os.path.exists(mask_path):
        mask = torch.from_numpy(np.asarray(Image.open(mask_path).convert("L")) > 127).cuda()
    rec = {k: [] for k in ("id", "pair", "size", "feat", "lo", "hi", "emb", "rawg", "dg", "proc_w", "mask_frac")}
    jobs = []
    for row in rows:
        jobs.append((row["id"], row["off"], row["len"], 0))
        if "poff" in row:
            jobs.append((row["id"], row["poff"], row["plen"], 1))

    def decode(job):
        id_, off, ln, is_pair = job
        return job, np.asarray(Image.open(io.BytesIO(blob[off:off + ln])).convert("RGB"))

    # JPEG decoding on a few threads ahead of the GPU; every resize on the GPU (bicubic for the teacher, area for
    # ZipDepth's input, the app's downscale being a GPU filter too)
    with ThreadPoolExecutor(4) as ex:
        for (id_, off, ln, is_pair), arr in ex.map(decode, jobs):
            img = torch.from_numpy(arr).cuda().permute(2, 0, 1)[None].float() / 255.0
            H0, W0 = img.shape[2], img.shape[3]
            disp, proc_w = None, 0
            if not is_pair and teacher is not None:
                d, proc_w = teacher(img)
                disp = 1.0 / d.clamp(min=1e-3)
            for si, s in enumerate(SIZES):
                w, h = zipembed.app_size(W0, H0, s)
                x = F.interpolate(img, size=(h, w), mode="area") if (h < H0 and w < W0) else \
                    F.interpolate(img, size=(h, w), mode="bilinear", align_corners=False)
                with torch.inference_mode():
                    dep, emb = zmodel(x)
                raw = dep[0, 0]
                feat, lo, hi = features(lib, raw.cpu().numpy())
                rg = dg = None
                if disp is not None:
                    dd = F.interpolate(disp[None, None], size=raw.shape, mode="bilinear", align_corners=False)[0, 0]
                    valid = torch.isfinite(dd) & (dd > 0)
                    if mask is not None:
                        valid &= ~F.interpolate(mask[None, None].float(), size=raw.shape, mode="nearest")[0, 0].bool()
                    rg, dg = groups(raw, dd, valid)
                rec["id"].append(id_)
                rec["pair"].append(is_pair)
                rec["size"].append(si)
                rec["feat"].append(feat)
                rec["lo"].append(lo)
                rec["hi"].append(hi)
                rec["emb"].append(emb[0].float().cpu().numpy().astype(np.float16))
                rec["rawg"].append(np.full(GROUPS, np.nan, np.float32) if rg is None else rg.cpu().numpy())
                rec["dg"].append(np.full(GROUPS, np.nan, np.float32) if dg is None else dg.cpu().numpy())
                rec["proc_w"].append(proc_w)
                rec["mask_frac"].append(0.0 if mask is None else float(mask.float().mean()))
    np.savez(dst + ".tmp.npz", **{k: np.array(v) for k, v in rec.items()})
    os.replace(dst + ".tmp.npz", dst)
    return len(rows)


def main():
    out, libp = sys.argv[1], sys.argv[2]
    args = sys.argv[3:]
    watch = None
    if "--watch" in args:
        i = args.index("--watch")
        watch = args[i + 1]
        args = args[:i] + args[i + 2:]
    packs_dir = None
    if "--packs" in args:
        i = args.index("--packs")
        packs_dir = args[i + 1]
        args = args[:i] + args[i + 2:]
    no_teacher = "--no-teacher" in args
    args = [a for a in args if a != "--no-teacher"]
    os.makedirs(out, exist_ok=True)
    lib = lib_load(libp)
    zmodel = zipembed.load()
    teacher = None if no_teacher else Teacher()
    t0, n = time.time(), 0
    for idx in args:
        mk = os.path.join(os.path.dirname(os.path.dirname(idx)), "mask", os.path.basename(idx)[:-6] + ".png")
        k = label_pack(idx, out, lib, zmodel, teacher, mk if os.path.exists(mk) else None)
        n += k
        print(time.strftime("%H:%M:%S"), os.path.basename(idx), k, "%.2f frames/s" % (n / (time.time() - t0)),
              flush=True)
    while watch:
        did = 0
        todo = []
        if packs_dir:
            todo += [(i, None) for i in sorted(glob.glob(os.path.join(packs_dir, "*.jsonl")))]
        for wd in watch.split(","):
            for done in sorted(glob.glob(os.path.join(wd, "meta", "*.jsonl.done"))):
                fid = os.path.basename(done)[:-11]
                todo.append((done[:-5], os.path.join(wd, "mask", fid + ".png")))
        for idx, mask in todo:
            if os.path.exists(os.path.join(out, os.path.basename(idx)[:-6] + ".npz")):
                continue
            k = label_pack(idx, out, lib, zmodel, teacher, mask)
            n += k
            did += 1
            print(time.strftime("%H:%M:%S"), os.path.basename(idx), k, "%.2f frames/s" % (n / (time.time() - t0)),
                  flush=True)
        if os.path.exists(os.path.join(out, "STOP")):
            break
        if not did:
            time.sleep(60)


if __name__ == "__main__":
    main()
