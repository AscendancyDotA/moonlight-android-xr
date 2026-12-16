"""Ground-truth sets into one layout: <root>/sets/<set>/img/<id>.png, gt/<id>.npy (float16 metres, 0 = invalid),
meta.json {id: {f: focal px at GT size, kind: indoor|outdoor, seq, idx, cap}}.
  /e/dev/iw3py.sh prep.py <root> nyu|diode|kitti|sintel
"""
import io
import json
import os
import sys
import tarfile
import zipfile

import numpy as np
from PIL import Image

root, which = sys.argv[1], sys.argv[2]
out = os.path.join(root, "sets", which)
os.makedirs(os.path.join(out, "img"), exist_ok=True)
os.makedirs(os.path.join(out, "gt"), exist_ok=True)
meta = {}


def put(id_, rgb, gt, **m):
    Image.fromarray(rgb).save(os.path.join(out, "img", id_ + ".png"))
    gt = np.where(np.isfinite(gt) & (gt > 0), gt, 0).astype(np.float32)
    np.save(os.path.join(out, "gt", id_ + ".npy"), np.minimum(gt, 60000).astype(np.float16))
    meta[id_] = m


if which == "nyu":
    import h5py
    import scipy.io
    test = scipy.io.loadmat(os.path.join(root, "splits.mat"))["testNdxs"].ravel() - 1
    with h5py.File(os.path.join(root, "nyu_depth_v2_labeled.mat"), "r") as f:
        imgs, deps = f["images"], f["depths"]
        for k, i in enumerate(test):
            rgb = np.asarray(imgs[i]).transpose(2, 1, 0)  # 480x640x3
            d = np.asarray(deps[i]).T
            put("nyu%04d" % i, np.ascontiguousarray(rgb), d, f=519.16, kind="indoor", cap=10.0,
                crop=[45, 471, 41, 601])
elif which == "diode":
    with tarfile.open(os.path.join(root, "val.tar.gz"), "r|gz") as t:
        pend = {}
        for mem in t:
            if not mem.isfile():
                continue
            name = mem.name
            data = t.extractfile(mem).read()
            base = os.path.basename(name)
            stem = base.replace("_depth_mask.npy", "").replace("_depth.npy", "").replace(".png", "")
            p = pend.setdefault(stem, {"kind": "indoor" if "/indoors/" in name else "outdoor"})
            if base.endswith("_depth_mask.npy"):
                p["mask"] = np.load(io.BytesIO(data))
            elif base.endswith("_depth.npy"):
                p["depth"] = np.load(io.BytesIO(data))[..., 0]
            elif base.endswith(".png"):
                p["rgb"] = np.asarray(Image.open(io.BytesIO(data)).convert("RGB"))
            if all(k in p for k in ("mask", "depth", "rgb")):
                d = np.where(p["mask"] > 0, p["depth"], 0)
                kind = p["kind"]
                put("diode_" + ("in_" if kind == "indoor" else "out_") + stem, p["rgb"], d, f=886.81, kind=kind,
                    cap=10.0 if kind == "indoor" else 80.0)
                del pend[stem]
elif which == "kitti":
    z = zipfile.ZipFile(os.path.join(root, "data_depth_selection.zip"))
    names = sorted(n for n in z.namelist() if "val_selection_cropped/image/" in n and n.endswith(".png"))
    for k, n in enumerate(names[::2]):
        base = os.path.basename(n)
        gtn = n.replace("/image/", "/groundtruth_depth/").replace("_sync_image_", "_sync_groundtruth_depth_")
        inn = n.replace("/image/", "/intrinsics/").replace(".png", ".txt")
        rgb = np.asarray(Image.open(io.BytesIO(z.read(n))).convert("RGB"))
        g = np.asarray(Image.open(io.BytesIO(z.read(gtn))), np.float32) / 256.0
        K = np.array(z.read(inn).decode().split(), np.float32).reshape(3, 3)
        put("kitti_" + base[:-4].replace("_sync_image", ""), rgb, g, f=float((K[0, 0] + K[1, 1]) / 2),
            kind="outdoor", cap=80.0)
elif which == "sintel":
    zi = zipfile.ZipFile(os.path.join(root, "MPI-Sintel-training_images.zip"))
    zd = zipfile.ZipFile(os.path.join(root, "MPI-Sintel-depth-training-20150305.zip"))
    dnames = sorted(n for n in zd.namelist() if n.endswith(".dpt"))
    imgset = set(zi.namelist())
    for n in dnames:
        seq = n.split("/")[-2]
        fr = os.path.basename(n)[:-4]
        imn = [m for m in (f"training/final/{seq}/{fr}.png",) if m in imgset]
        if not imn:
            continue
        b = zd.read(n)
        w, h = np.frombuffer(b[4:12], np.int32)
        d = np.frombuffer(b[12:], np.float32).reshape(h, w)
        cb = zd.read(n.replace("/depth/", "/camdata_left/").replace(".dpt", ".cam"))
        M = np.frombuffer(cb[4:4 + 72], np.float64).reshape(3, 3)
        rgb = np.asarray(Image.open(io.BytesIO(zi.read(imn[0]))).convert("RGB"))
        put(f"sintel_{seq}_{fr}", rgb, d, f=float((M[0, 0] + M[1, 1]) / 2), kind="cgi", cap=80.0, seq=seq,
            idx=int(fr.split("_")[1]))
with open(os.path.join(out, "meta.json"), "w") as fh:
    json.dump(meta, fh)
print(which, len(meta))
