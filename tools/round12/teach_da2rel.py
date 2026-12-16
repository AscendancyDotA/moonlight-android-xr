"""Round 12 test 2 teacher: Depth Anything V2 Large (relative, iw3 Any_V2_L, 518) over packed frames, for the anime
fine-tune of ZipDepth. Disparity maps (near = high, affine invariant) saved float16 at short side STORE, one npz per
pack ({id: map}).
  /e/dev/iw3py.sh tools/round12/teach_da2rel.py <out dir> <pack index.jsonl> [...]
"""
import io
import json
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, ".")
import numpy as np  # noqa: E402
import torch  # noqa: E402
import torch.nn.functional as F  # noqa: E402
from PIL import Image  # noqa: E402

import iw3.models  # noqa: E402,F401
from iw3.depth_models.depth_anything_model import DepthAnythingModel  # noqa: E402

STORE = 224
BATCH = 8


def pack_of(idx):
    p = idx[:-6] + ".pack"
    if os.path.exists(p):
        return p
    return os.path.join(os.path.dirname(os.path.dirname(idx)), "pack", os.path.basename(idx)[:-6] + ".pack")


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    m = DepthAnythingModel("Any_V2_L").load(gpu=0, resolution=518)
    t0, n = time.time(), 0
    for idx in sys.argv[2:]:
        name = os.path.basename(idx)[:-6]
        dst = os.path.join(out, name + ".npz")
        if os.path.exists(dst):
            continue
        rows = [json.loads(line) for line in open(idx) if line.strip()]
        blob = open(pack_of(idx), "rb").read()

        def dec(r):
            return r["id"], np.asarray(Image.open(io.BytesIO(blob[r["off"]:r["off"] + r["len"]])).convert("RGB"))

        res = {}
        pend = []

        def run(items):
            x = torch.from_numpy(np.stack([a for _, a in items])).cuda().permute(0, 3, 1, 2).float() / 255.0
            with torch.inference_mode():
                z = m.infer(x, tta=False, enable_amp=True, edge_dilation=0, depth_aa=False).float()
            z = z.reshape(len(items), 1, z.shape[-2], z.shape[-1])
            h, w = z.shape[-2:]
            s = STORE / min(h, w)
            z = F.interpolate(z, size=(max(1, round(h * s)), max(1, round(w * s))), mode="area")
            for (id_, _), zz in zip(items, z):
                res[id_] = zz[0].cpu().numpy().astype(np.float16)

        with ThreadPoolExecutor(4) as ex:
            for id_, a in ex.map(dec, rows):
                if pend and pend[0][1].shape != a.shape:
                    run(pend)
                    pend = []
                pend.append((id_, a))
                if len(pend) == BATCH:
                    run(pend)
                    pend = []
            if pend:
                run(pend)
        np.savez(dst + ".tmp.npz", **res)
        os.replace(dst + ".tmp.npz", dst)
        n += len(rows)
        print(time.strftime("%H:%M:%S"), name, len(rows), "%.1f maps/s" % (n / (time.time() - t0)), flush=True)


if __name__ == "__main__":
    main()
