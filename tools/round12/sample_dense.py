"""Dense anime frames for the ZipDepth anime fine-tune (round 12 test 2): every file decoded front to back once
(sequential reads of the share, no seeking), one frame every STEP seconds kept when it is not dark/flat and differs
from the last kept one, written as packs (960 wide JPEG) with a per file subtitle/overlay mask like sample_games.py
(--subs band). Unreadable files are skipped; truncated ones are used as far as they decode.

  /e/dev/iw3py.sh tools/round12/sample_dense.py <share dir> <out dir> [--step 2.0] [--workers 2]
Writes <out>/pack/<fid>.pack, <out>/meta/<fid>.jsonl(.done), <out>/mask/<fid>.png, <out>/files.json.
"""
import json
import multiprocessing as mp
import os
import sys
import time

import av
import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sample_games as sg  # noqa: E402


def work(args):
    path, out, step = args
    name = os.path.basename(path)
    fid = sg.fid_of(name)
    meta = os.path.join(out, "meta", fid + ".jsonl")
    if os.path.exists(meta + ".done"):
        return name, "skip"
    t0 = time.time()
    recs, grays, pack, packed, last, nxt = [], [], [], 0, None, 0.0
    try:
        c = av.open(path, options={"err_detect": "ignore_err"})
        v = c.streams.video[0]
        v.thread_type = "AUTO"
        for fr in c.decode(v):
            t = float(fr.pts * v.time_base) if fr.pts is not None else nxt
            if t < nxt:
                continue
            nxt = t + step
            rgb = fr.to_ndarray(format="rgb24")
            g = sg.small_gray(rgb)
            if not sg.usable(g) or (last is not None and np.abs(g - last).mean() < 3.0):
                continue
            last = g
            grays.append(g)
            data = sg.jpeg(rgb)
            recs.append({"id": "%s_%04d" % (fid, len(recs)), "file": name, "t": round(t, 2), "off": packed,
                         "len": len(data)})
            pack.append(data)
            packed += len(data)
    except Exception as e:  # noqa: BLE001
        if not recs:
            return name, "unreadable %r" % e
    with open(os.path.join(out, "pack", fid + ".pack"), "wb") as f:
        f.write(b"".join(pack))
    m = sg.overlay_mask(grays, True) if len(grays) >= 12 else np.zeros((sg.MASK_H, sg.MASK_W), bool)
    Image.fromarray((m * 255).astype(np.uint8)).save(os.path.join(out, "mask", fid + ".png"))
    with open(meta, "w") as f:
        for r in recs:
            f.write(json.dumps(r) + "\n")
    open(meta + ".done", "w").close()
    return name, "%d frames, mask %.1f %%, %.0f s" % (len(recs), 100 * m.mean(), time.time() - t0)


def main():
    share, out = sys.argv[1], sys.argv[2]
    step = float(sys.argv[sys.argv.index("--step") + 1]) if "--step" in sys.argv else 2.0
    workers = int(sys.argv[sys.argv.index("--workers") + 1]) if "--workers" in sys.argv else 2
    for d in ("pack", "mask", "meta"):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    files = sorted(os.path.join(share, f) for f in os.listdir(share) if f.lower().endswith((".mp4", ".mkv", ".part")))
    json.dump({sg.fid_of(os.path.basename(f)): [os.path.basename(f), os.path.getsize(f)] for f in files},
              open(os.path.join(out, "files.json"), "w"), indent=0)
    with mp.Pool(workers) as pool:
        for name, msg in pool.imap_unordered(work, [(f, out, step) for f in files]):
            print(time.strftime("%H:%M:%S"), name, msg, flush=True)


if __name__ == "__main__":
    main()
