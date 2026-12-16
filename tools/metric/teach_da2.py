"""Like teach.py, for several DA2 metric models at once, images prefetched in threads, skipping maps already written.
  cd /e/dev/nunif-lab && python teach2.py <root> <set,set> <model,model> [--every N]
"""
import json
import os
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, ".")
import numpy as np  # noqa: E402
import torch  # noqa: E402
from PIL import Image  # noqa: E402

import iw3.models  # noqa: E402,F401
from iw3.depth_model_factory import create_depth_model  # noqa: E402

root = sys.argv[1]
sets = sys.argv[2].split(",")
models = sys.argv[3].split(",")
every = int(sys.argv[sys.argv.index("--every") + 1]) if "--every" in sys.argv else 1
nets = {}
for mname in models:
    tag = mname.split("_")[1]
    m = create_depth_model(f"Any_V2_{tag[0]}_{tag[1]}")
    m.load(gpu=0, resolution=518)
    m.disable_ema()
    nets[mname] = m
print("loaded", list(nets), flush=True)
pool = ThreadPoolExecutor(6)
for s in sets:
    sd = os.path.join(root, "sets", s)
    meta = json.load(open(os.path.join(sd, "meta.json")))
    ids = sorted(meta)[::every]
    for mname in nets:
        os.makedirs(os.path.join(root, "pred", mname, s), exist_ok=True)
    todo = [i for i in ids if not all(os.path.exists(os.path.join(root, "pred", m, s, i + ".npy")) for m in nets)]
    load = lambda i: (i, Image.open(os.path.join(sd, "img", i + ".png")).convert("RGB"))  # noqa: E731
    ts = {m: [] for m in nets}
    t0 = time.time()
    for k, (id_, im) in enumerate(pool.map(load, todo)):
        for mname, m in nets.items():
            dst = os.path.join(root, "pred", mname, s, id_ + ".npy")
            if os.path.exists(dst):
                continue
            torch.cuda.synchronize()
            t = time.time()
            with torch.inference_mode():
                d = -m.infer(im, tta=False, enable_amp=True, edge_dilation=0, depth_aa=False).float()
            d = d.squeeze()
            torch.cuda.synchronize()
            ts[mname].append(time.time() - t)
            np.save(dst, d.cpu().numpy().astype(np.float16))
        if k % 100 == 0:
            print(s, k, len(todo), f"{(time.time() - t0) / (k + 1):.2f} s/img", flush=True)
    for mname in nets:
        p = os.path.join(root, "pred", mname, s, "_info.json")
        info = json.load(open(p)) if os.path.exists(p) else {}
        if ts[mname]:
            info["_ms"] = 1000 * float(np.median(ts[mname]))
        json.dump(info, open(p, "w"))
    print(s, "done", {m: round(1000 * float(np.median(v)), 1) for m, v in ts.items() if v}, flush=True)
