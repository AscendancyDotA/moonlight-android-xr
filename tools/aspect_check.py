#!/usr/bin/env python3
"""
How to feed a picture that is not 16:9 to ZipDepth's 16:9 exports.

The 3D tab's crop can leave a 4:3 picture (or any other shape), while every
detail step is a 16:9 export. Three ways to get the picture in, compared on
4:3 photos against ZipDepth itself run at a large 4:3 input, in torch:

  stretch  the picture squashed into the 16:9 input, the map stretched back
  pad      the picture kept in shape in the middle of the 16:9 input, the
           sides edge-padded, and the map cropped back to the picture
  native   a 4:3 input of about the same pixels (what a 4:3 export would do)

Each map is aligned to the reference by least squares in scale and shift
(the model gives relative inverse depth) and scored by correlation and mean
absolute error over the reference's range. Run from the repo with the
converter's venv (torch, pillow, numpy), as tools/convert_zipdepth.py is:

    python tools/aspect_check.py

What it gave on ten picsum photos and the repo's example (correlation):

    shape   budget  stretch  pad     own shape
    4:3     Medium  0.9626   0.9575  0.9665 (448x320)
    4:3     High    0.9700   0.9619  0.9691 (512x384)
    4:3     Native  0.9728   0.9638  0.9736 (576x416)
    2.39:1  Medium  0.9765   0.9586  0.9809 (576x256)
    2.39:1  High    0.9816   0.9698  0.9836 (736x320)
    2.39:1  Native  0.9808   0.9736  0.9851 (800x320)

Padding is the worst everywhere; an export at the picture's own shape gains
at most 0.004 over stretching, not worth a second ladder of 12 MB exports,
so the app stretches and says so on the stats overlay.
"""
import io
import os
import sys
import urllib.request

import numpy as np
import torch
import torch.nn.functional as F
from PIL import Image

sys.argv = [sys.argv[0], "--width", "512", "--height", "288"]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import convert_zipdepth as cz  # noqa: E402

# Per picture shape: its aspect, the reference input, and per budget the 16:9
# export and an input of that shape with about the same pixels
SHAPES = [
    ("4:3", 4.0 / 3.0, (1024, 768), [
        ("Medium", (512, 288), (448, 320)),
        ("High", (640, 352), (512, 384)),
        ("Native", (672, 384), (576, 416)),
    ]),
    ("2.39:1", 2.39, (1216, 512), [
        ("Medium", (512, 288), (576, 256)),
        ("High", (640, 352), (736, 320)),
        ("Native", (672, 384), (800, 320)),
    ]),
]


def images(aspect):
    out = []
    w = 1216
    h = int(round(w / aspect))
    for seed in ["city", "room", "forest", "anime", "car", "people", "street", "desk",
                 "kitchen", "mountain"]:
        try:
            data = urllib.request.urlopen(
                "https://picsum.photos/seed/%s/%d/%d" % (seed, w, h), timeout=20).read()
            out.append(Image.open(io.BytesIO(data)).convert("RGB"))
        except Exception as e:  # offline: the repo's photo alone
            print("skip", seed, e)
    ex = Image.open(cz.EXAMPLE).convert("RGB")
    ew, eh = ex.size
    if ew / eh > aspect:
        cw = int(eh * aspect)
        ex = ex.crop(((ew - cw) // 2, 0, (ew - cw) // 2 + cw, eh))
    else:
        ch = int(ew / aspect)
        ex = ex.crop((0, (eh - ch) // 2, ew, (eh - ch) // 2 + ch))
    out.append(ex)
    return out


def run(model, img, w, h):
    x = np.asarray(img.resize((w, h), Image.BILINEAR), np.float32) / 255.0
    t = torch.from_numpy(x).permute(2, 0, 1)[None]
    with torch.no_grad():
        return model(t)[0].numpy()


def to_ref(d, ref):
    return np.asarray(Image.fromarray(d.astype(np.float32)).resize(ref, Image.BILINEAR))


def padded(model, img, w, h, aspect):
    # The picture in shape, centred, the rest repeating its edge lines
    if aspect < w / h:
        cw, ch = int(round(h * aspect)), h
    else:
        cw, ch = w, int(round(w / aspect))
    x = np.asarray(img.resize((cw, ch), Image.BILINEAR), np.float32) / 255.0
    left, top = (w - cw) // 2, (h - ch) // 2
    x = np.pad(x, ((top, h - ch - top), (left, w - cw - left), (0, 0)), mode="edge")
    t = torch.from_numpy(x).permute(2, 0, 1)[None]
    with torch.no_grad():
        d = model(t)[0].numpy()
    return d[top:top + ch, left:left + cw]


def score(d, ref):
    a = d.ravel().astype(np.float64)
    r = ref.ravel().astype(np.float64)
    A = np.stack([a, np.ones_like(a)], 1)
    s, b = np.linalg.lstsq(A, r, rcond=None)[0]
    al = s * a + b
    rng = np.percentile(r, 98) - np.percentile(r, 2)
    return np.corrcoef(a, r)[0, 1], np.abs(al - r).mean() / max(rng, 1e-6)


def main():
    cz.fetch()
    export = cz.repo_export()
    model = cz.Squeezed(cz.load(export)).eval()
    print("%-7s %-7s %-8s %-9s %8s %8s" % ("shape", "budget", "way", "input", "corr", "err"))
    for shape, aspect, refSize, budgets in SHAPES:
        imgs = images(aspect)
        refs = [run(model, im, *refSize) for im in imgs]
        for name, wide, own in budgets:
            rows = {
                "stretch": (wide, lambda im: to_ref(run(model, im, *wide), refSize)),
                "pad": (wide, lambda im: to_ref(padded(model, im, *wide, aspect), refSize)),
                "native": (own, lambda im: to_ref(run(model, im, *own), refSize)),
            }
            for way, (size, fn) in rows.items():
                cs, es = [], []
                for im, ref in zip(imgs, refs):
                    c, e = score(fn(im), ref)
                    cs.append(c)
                    es.append(e)
                print("%-7s %-7s %-8s %4dx%-4d %8.4f %8.4f" % (shape, name, way, size[0],
                                                              size[1], np.mean(cs),
                                                              np.mean(es)))


if __name__ == "__main__":
    main()
