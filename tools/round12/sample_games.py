"""Round 12 training frames from the owner's game recordings on the share (F:, \\\\Desktop-t29enm0\\obs).

Sparse: per file about one sample per SPACING bytes of video (~90 MB, roughly 10-20 s of play), each the
first keyframe after the spot plus the frame PAIR_S later (the pair for the temporal term). Only the bytes of the
sampled fragments cross the network (mp4frames.py). Dark, flat (menus, loading, black) and near-duplicate
samples are skipped. After a file, its static overlay (HUD, minimap, webcam, watermark) is found as the pixels that
stay put over all of the file's samples - little colour change or an edge in most samples at the same place -
and written as a mask (white = overlay, left out of the loss).

  /e/dev/iw3py.sh tools/round12/sample_games.py <share dir> <out dir> [--workers 3] [--spacing-mb 90] [--subs]
--subs also masks a bottom band where text keeps appearing (burned in anime subtitles).
Writes <out>/pack/<fid>.pack (the file's JPEGs, 960 wide, back to back: E: is an IOPS bound virtual disk where
tens of thousands of small files crawl), <out>/meta/<fid>.jsonl (id, offsets "off"/"len" and the pair's
"poff"/"plen"), <out>/mask/<fid>.png (240x135), <out>/files.json.
"""
import hashlib
import io
import json
import multiprocessing as mp
import os
import re
import sys
import time

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mp4frames  # noqa: E402

OUT_W = 960
PAIR_S = 0.5
MASK_W, MASK_H = 240, 135


def fid_of(name):
    return hashlib.sha1(name.encode("utf-8")).hexdigest()[:10]


def small_gray(rgb):
    return np.asarray(Image.fromarray(rgb).convert("L").resize((MASK_W, MASK_H), Image.BOX), np.float32)


def usable(g):
    """Not dark, not flat (menus/loading/black)."""
    return g.mean() > 14 and g.std() > 12 and (np.abs(np.diff(g, axis=1)) > 6).mean() > 0.05


def jpeg(rgb):
    im = Image.fromarray(rgb)
    w, h = im.size
    if w != OUT_W:
        im = im.resize((OUT_W, max(2, int(round(h * OUT_W / w / 2)) * 2)), Image.BILINEAR)
    buf = io.BytesIO()
    im.save(buf, "JPEG", quality=90)
    return buf.getvalue()


def overlay_mask(grays, subs=False):
    """Static overlay: pixels whose value hardly moves over the file's samples, or that carry an edge in most of
    them. grays: list of MASK_H x MASK_W float arrays from samples hours apart."""
    g = np.stack(grays)
    std = g.std(0)
    gx = np.abs(np.diff(g, axis=2, prepend=g[:, :, :1]))
    gy = np.abs(np.diff(g, axis=1, prepend=g[:, :1, :]))
    edge = ((gx + gy) > 18).mean(0)
    m = (std < 8.0) | (edge > 0.5)
    if subs:
        # burned in subtitles: changing text in the same band, so an edge in a fair share of the samples there
        band = np.zeros_like(m)
        band[int(MASK_H * 0.70):] = True
        m |= band & (edge > 0.15)
    # a mostly static picture (a long menu, an idle screen) is not an overlay everywhere: keep the mask only when it
    # stays a minority of the frame
    im = Image.fromarray((m * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5))
    m = np.asarray(im) > 0
    if m.mean() > 0.35:
        m[:] = False
    return m


def work(args):
    path, out, spacing, subs = args
    name = os.path.basename(path)
    fid = fid_of(name)
    meta_path = os.path.join(out, "meta", fid + ".jsonl")
    if os.path.exists(meta_path + ".done"):
        return name, "skip"
    t0 = time.time()
    try:
        r = mp4frames.open_reader(path)
    except Exception as e:  # noqa: BLE001
        return name, "open failed %r" % e
    size = os.path.getsize(path)
    n = max(24, int(size / spacing))
    recs, grays, last = [], [], None
    pack, packed = [], 0
    for k in range(n):
        pos = (k + 0.5) / n
        res = None
        for retry in range(3):
            p = min(0.999, pos + retry * 0.15 / n)
            try:
                if isinstance(r, mp4frames.FragReader):
                    res = r.frames_near(int(p * size), PAIR_S)
                else:
                    res = r.frames_at(p * r.duration, PAIR_S)
            except Exception:  # noqa: BLE001
                res = None
            if not res or res[0] is None:
                continue
            g = small_gray(res[0][0])
            if not usable(g):
                res = None
                continue
            if last is not None and np.abs(g - last).mean() < 2.0:
                res = None
                continue
            break
        if not res:
            continue
        first, pair = res
        last = g
        grays.append(g)
        base = "%s_%04d" % (fid, k)
        data = jpeg(first[0])
        rec = {"id": base, "file": name, "t": round(first[1], 3), "src_wh": [first[0].shape[1], first[0].shape[0]],
               "off": packed, "len": len(data)}
        pack.append(data)
        packed += len(data)
        if pair is not None:
            data = jpeg(pair[0])
            rec.update(pair_dt=round(pair[1] - first[1], 3), poff=packed, plen=len(data))
            pack.append(data)
            packed += len(data)
        recs.append(rec)
    r.close()
    with open(os.path.join(out, "pack", fid + ".pack"), "wb") as f:
        f.write(b"".join(pack))
    m = overlay_mask(grays, subs) if len(grays) >= 12 else np.zeros((MASK_H, MASK_W), bool)
    Image.fromarray((m * 255).astype(np.uint8)).save(os.path.join(out, "mask", fid + ".png"))
    with open(meta_path, "w") as f:
        for rec in recs:
            rec["mask_frac"] = round(float(m.mean()), 4)
            f.write(json.dumps(rec) + "\n")
    open(meta_path + ".done", "w").close()
    return name, "%d/%d kept, mask %.1f %%, %.0f s" % (len(recs), n, 100 * m.mean(), time.time() - t0)


def main():
    share, out = sys.argv[1], sys.argv[2]
    workers = int(sys.argv[sys.argv.index("--workers") + 1]) if "--workers" in sys.argv else 3
    spacing = float(sys.argv[sys.argv.index("--spacing-mb") + 1]) * 1e6 if "--spacing-mb" in sys.argv else 90e6
    for d in ("pack", "mask", "meta"):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    files = sorted((os.path.join(share, f) for f in os.listdir(share) if f.lower().endswith((".mp4", ".mkv"))),
                   key=os.path.getsize, reverse=True)
    # OBS copies: X.mp4 and X.remuxed.mp4 are the same recording; sample one of them
    base = {re.sub(r"(\.remuxed.*)?\.mp4$", "", os.path.basename(f), flags=re.I) for f in files
            if ".remuxed" not in os.path.basename(f)}
    files = [f for f in files if ".remuxed" not in os.path.basename(f)
             or re.sub(r"(\.remuxed.*)?\.mp4$", "", os.path.basename(f), flags=re.I) not in base]
    if "--only" in sys.argv:
        files = [f for f in files if sys.argv[sys.argv.index("--only") + 1] in f]
    fj = os.path.join(out, "files.json")
    known = json.load(open(fj)) if os.path.exists(fj) else {}
    known.update({fid_of(os.path.basename(f)): [os.path.basename(f), os.path.getsize(f)] for f in files})
    json.dump(known, open(fj, "w"), indent=0)
    print(len(files), "files", sum(os.path.getsize(f) for f in files) / 1e12, "TB", flush=True)
    with mp.Pool(workers) as pool:
        for name, msg in pool.imap_unordered(work, [(f, out, spacing, "--subs" in sys.argv) for f in files]):
            print(time.strftime("%H:%M:%S"), name, msg, flush=True)


if __name__ == "__main__":
    main()
