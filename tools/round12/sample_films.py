"""Round 12 training frames from freely licensed films on disk (Blender open movies, Morevna): one frame every SPACING
seconds plus the frame PAIR_S later, dark/flat frames skipped, written as packs like sample_games.py.

Frames close to the stability clips of tools/metric (Tears of Steel tos_in/tos_out, Sintel trailer st_alley) are left
out: every sample is compared with thumbnails of those clips and everything within EXCLUDE_S of a match is dropped.
The Sintel film is not used at all (the MPI Sintel ground truth set is rendered from its shots).

  /e/dev/iw3py.sh tools/round12/sample_films.py <out dir> <clips dir> name=path [name=path ...]
"""
import io
import json
import os
import sys

import av
import numpy as np
from PIL import Image

SPACING = 1.0
PAIR_S = 0.5
OUT_W = 960
EXCLUDE_S = 20.0
MATCH_MAD = 7.0


def thumb(im):
    return np.asarray(im.convert("L").resize((64, 36), Image.BOX), np.float32)


def clip_thumbs(clips):
    th = []
    for c in sorted(os.listdir(clips)):
        d = os.path.join(clips, c, "img")
        if not os.path.isdir(d):
            continue
        for f in sorted(os.listdir(d))[::6]:
            th.append(thumb(Image.open(os.path.join(d, f))))
    return np.stack(th)


def jpeg(im):
    w, h = im.size
    if w != OUT_W:
        im = im.resize((OUT_W, max(2, int(round(h * OUT_W / w / 2)) * 2)), Image.BILINEAR)
    b = io.BytesIO()
    im.save(b, "JPEG", quality=90)
    return b.getvalue()


def main():
    out, clips = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    ref = clip_thumbs(clips)
    print(len(ref), "clip thumbnails", flush=True)
    for arg in sys.argv[3:]:
        name, path = arg.split("=", 1)
        if os.path.exists(os.path.join(out, "film_%s.jsonl" % name)):
            continue
        c = av.open(path)
        v = c.streams.video[0]
        samples = []  # (t, first JPEG, its thumbnail, pair JPEG or None)
        nxt, want_pair, cur = 0.0, None, None
        for fr in c.decode(v):
            t = float(fr.pts * v.time_base) if fr.pts is not None else 0.0
            if cur is not None and t >= want_pair:
                samples.append(cur + (jpeg(fr.to_image()),))
                cur = None
            if t >= nxt:
                if cur is not None:
                    samples.append(cur + (None,))
                im = fr.to_image()
                g = thumb(im)
                nxt = t + SPACING
                if g.mean() < 14 or g.std() < 10:
                    cur = None
                    continue
                cur = (t, jpeg(im), g)
                want_pair = t + PAIR_S
        c.close()
        # clip windows
        hits = [t for t, _, g, _ in samples if np.abs(ref - g[None]).mean((1, 2)).min() < MATCH_MAD]
        keep = [s for s in samples if not any(abs(s[0] - h) < EXCLUDE_S for h in hits)]
        blobs, rows, off = [], [], 0
        for k, (t, data, _, pdata) in enumerate(keep):
            row = {"id": "film_%s_%04d" % (name, k), "t": round(t, 2), "off": off, "len": len(data)}
            blobs.append(data)
            off += len(data)
            if pdata is not None:
                data = pdata
                row.update(poff=off, plen=len(data), pair_dt=PAIR_S)
                blobs.append(data)
                off += len(data)
            rows.append(json.dumps(row))
        with open(os.path.join(out, "film_%s.pack" % name), "wb") as f:
            f.write(b"".join(blobs))
        with open(os.path.join(out, "film_%s.jsonl" % name), "w") as f:
            f.write("\n".join(rows) + "\n")
        print(name, len(samples), "samples,", len(hits), "clip matches at", [round(h) for h in hits[:8]],
              "->", len(keep), "kept", flush=True)


if __name__ == "__main__":
    main()
