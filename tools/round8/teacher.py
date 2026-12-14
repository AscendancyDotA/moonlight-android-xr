#!/usr/bin/env python3
#
# Round 8 lab, second step (iw3 venv, GPU): the metric teachers for the
# learned shift. Depth Anything V2 Metric Large, indoor (Hypersim, up to 20 m)
# and outdoor (Virtual KITTI 2, up to 80 m), both from the same family as
# ZipDepth's own teacher (DA-V2-L relative). The weights are CC-BY-NC 4.0 and
# stay on this PC: only the tiny network trained on their numbers ships.
# Each picture's metric depth, in metres at the ZipDepth input shape, goes to
# <out>/<name>_N.npy (indoor) and <name>_K.npy (outdoor) as float16.
#   /e/dev/iw3py.sh tools/round8/teacher.py <in-dir> <out-dir> [--models N,K] [--size L|S]
import os
import sys

sys.path.insert(0, ".")

import numpy as np  # noqa: E402
import torch  # noqa: E402
import torch.nn.functional as F  # noqa: E402
from PIL import Image  # noqa: E402


def zip_shape(w0, h0, short=288):
    if w0 >= h0:
        return short, min(4 * short, max(32, int(round(short * w0 / h0 / 32.0)) * 32))
    return min(4 * short, max(32, int(round(short * h0 / w0 / 32.0)) * 32)), short


def main():
    src, out = sys.argv[1], sys.argv[2]
    models = sys.argv[sys.argv.index("--models") + 1].split(",") if "--models" in sys.argv else ["N", "K"]
    size = sys.argv[sys.argv.index("--size") + 1] if "--size" in sys.argv else "L"
    only = sys.argv[sys.argv.index("--only") + 1].split(",") if "--only" in sys.argv else None
    os.makedirs(out, exist_ok=True)
    import iw3.models  # noqa: F401
    from iw3.depth_model_factory import create_depth_model

    names = sorted(f for f in os.listdir(src) if f.lower().endswith((".jpg", ".png", ".jpeg")))
    if only:
        names = [n for n in names if os.path.splitext(n)[0] in only]
    for tag in models:
        model = create_depth_model(f"Any_V2_{tag}_{size}")
        model.load(gpu=0, resolution=518)
        model.disable_ema()
        suffix = f"_{tag}" if size == "L" else f"_{tag}{size}"
        for k, f in enumerate(names):
            name = os.path.splitext(f)[0]
            dst = os.path.join(out, name + suffix + ".npy")
            if os.path.exists(dst):
                continue
            im = Image.open(os.path.join(src, f)).convert("RGB")
            h, w = zip_shape(*im.size)
            with torch.inference_mode():
                d = model.infer(im, tta=False, enable_amp=True, edge_dilation=0, depth_aa=False)
            d = -d.float()  # iw3 hands metric depth back negated
            if d.ndim == 3:
                d = d.unsqueeze(0)
            d = F.interpolate(d, size=(h, w), mode="bilinear", align_corners=False, antialias=True)
            np.save(dst, d[0, 0].cpu().numpy().astype(np.float16))
            if k % 200 == 0:
                dd = d[0, 0]
                print(f"{tag}{size} {k}/{len(names)} {name} {w}x{h} {dd.min():.2f}..{dd.max():.2f} m",
                      flush=True)
        del model
        torch.cuda.empty_cache()


if __name__ == "__main__":
    main()
