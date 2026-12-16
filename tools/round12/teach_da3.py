"""Round 12 teacher: Depth Anything 3 Metric Large (Apache-2.0) over training frames, on the GPU (iw3 venv).

Saves the network's raw output (canonical depth; metres = raw * focal_px / 300 with the focal length at the processed
size, so any field of view is a constant factor applied later: focal_px = proc_w / 2 / tan(hfov / 2)) as float16 at a
third of the processed size, and <out>/_info.jsonl lines {"id", "proc": [w, h]}.
Short side 504 as in tools/metric/teach.py, aspect kept (long side a multiple of 14), up to 4:1.

  /e/dev/iw3py.sh tools/round12/teach_da3.py <out dir> <list.txt of image paths> [--batch 8]
ids are the file names without extension; a pair frame (..p.jpg) is skipped.
"""
import json
import os
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from queue import Queue

sys.path.insert(0, ".")
import numpy as np  # noqa: E402
import torch  # noqa: E402
import torch.nn.functional as F  # noqa: E402
from PIL import Image  # noqa: E402

RES = 504
STORE_DIV = 3


def load_da3m():
    hub = os.path.abspath("iw3/pretrained_models/hub/nagadomi_Depth-Anything-3_iw3_main/src")
    sys.path.insert(0, hub)
    import safetensors.torch
    from depth_anything_3.cfg import create_object, load_config
    from depth_anything_3.registry import MODEL_REGISTRY
    model = create_object(load_config(MODEL_REGISTRY["da3metric-large"]))
    sd = safetensors.torch.load_file("iw3/pretrained_models/hub/checkpoints/da3metric-large.safetensors")
    sd = {k[len("model."):]: v for k, v in sd.items() if k.startswith("model.")}
    _, unexpected = model.load_state_dict(sd, strict=False)
    assert not unexpected, unexpected
    return model.eval().cuda()


def proc_size(w, h):
    if h <= w:
        nh, nw = RES, int(w * RES / h)
        nw = min(nw - nw % 14, 4 * RES - (4 * RES) % 14)
    else:
        nw, nh = RES, int(h * RES / w)
        nh = min(nh - nh % 14, 4 * RES - (4 * RES) % 14)
    return nw, nh


def prep(path):
    im = Image.open(path).convert("RGB")
    nw, nh = proc_size(*im.size)
    x = np.asarray(im.resize((nw, nh), Image.BICUBIC), np.uint8)
    return os.path.splitext(os.path.basename(path))[0], x


def main():
    out, lst = sys.argv[1], sys.argv[2]
    batch = int(sys.argv[sys.argv.index("--batch") + 1]) if "--batch" in sys.argv else 8
    os.makedirs(out, exist_ok=True)
    paths = [p.strip() for p in open(lst, encoding="utf-8") if p.strip()]
    paths = [p for p in paths if not p.endswith("p.jpg")
             and not os.path.exists(os.path.join(out, os.path.splitext(os.path.basename(p))[0] + ".npy"))]
    print(len(paths), "to label", flush=True)
    model = load_da3m()
    mean = torch.tensor([0.485, 0.456, 0.406]).reshape(1, 3, 1, 1).cuda()
    std = torch.tensor([0.229, 0.224, 0.225]).reshape(1, 3, 1, 1).cuda()
    info = open(os.path.join(out, "_info.jsonl"), "a")
    q = Queue(maxsize=64)

    def feeder():
        with ThreadPoolExecutor(6) as ex:
            for r in ex.map(prep, paths):
                q.put(r)
        q.put(None)

    threading.Thread(target=feeder, daemon=True).start()
    pending = {}
    t0, n = time.time(), 0

    def run(items):
        x = torch.from_numpy(np.stack([a for _, a in items])).cuda().permute(0, 3, 1, 2).float() / 255.0
        x = ((x - mean) / std).unsqueeze(1)
        with torch.inference_mode(), torch.autocast(device_type="cuda", dtype=torch.float16):
            z = model(x)["depth"]
        z = z.reshape(len(items), 1, x.shape[-2], x.shape[-1]).float()
        h, w = x.shape[-2] // STORE_DIV, x.shape[-1] // STORE_DIV
        z = F.interpolate(z, size=(h, w), mode="area")
        z = z.cpu().numpy().astype(np.float16)
        for (id_, a), m in zip(items, z):
            np.save(os.path.join(out, id_ + ".npy"), m[0])
            info.write(json.dumps({"id": id_, "proc": [a.shape[1], a.shape[0]]}) + "\n")

    while True:
        r = q.get()
        if r is None:
            break
        key = r[1].shape
        pending.setdefault(key, []).append(r)
        if len(pending[key]) == batch:
            run(pending.pop(key))
            n += batch
            if n % (batch * 100) == 0:
                info.flush()
                print(n, len(paths), "%.1f maps/s" % (n / (time.time() - t0)), flush=True)
        # odd sizes (photos) would wait for a full batch forever: run anything that has waited long
        if sum(len(v) for v in pending.values()) > 4 * batch:
            key = max(pending, key=lambda k: len(pending[k]))
            items = pending.pop(key)
            run(items)
            n += len(items)
    for items in pending.values():
        run(items)
        n += len(items)
    info.close()
    print("done", n, "%.1f maps/s" % (n / (time.time() - t0)), flush=True)


if __name__ == "__main__":
    main()
