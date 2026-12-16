"""The shipped ZipDepth export's two outputs on a folder of pictures, as the app runs it (CPU LiteRT, aspect-true
input at a short side, BOX resize): the map (<id>.npy, only where missing) and the picture summary (<id>_s.npy,
576 floats), for the round 12 evaluation on the ground truth sets and clips.
  WSL: ~/mlxr/conv/bin/python zip_summary.py <repo> <img dir> <out dir> <short>
"""
import os
import sys
import time

import numpy as np
from PIL import Image

repo, src, out, short = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
os.makedirs(out, exist_ok=True)
import tensorflow as tf  # noqa: E402

it = tf.lite.Interpreter(model_path=os.path.join(repo, "app/src/main/assets/zipdepth_resizable_fp16.tflite"),
                         num_threads=8)
inp = it.get_input_details()[0]["index"]
shape = None
ts = []
names = sorted(f for f in os.listdir(src) if f.endswith((".png", ".jpg")))
for k, f in enumerate(names):
    base = os.path.splitext(f)[0]
    dst = os.path.join(out, base + "_s.npy")
    if os.path.exists(dst):
        continue
    im = Image.open(os.path.join(src, f)).convert("RGB")
    w0, h0 = im.size
    if w0 >= h0:
        h, w = short, min(4 * short, max(32, int(round(short * w0 / h0 / 32.0)) * 32))
    else:
        w, h = short, min(4 * short, max(32, int(round(short * h0 / w0 / 32.0)) * 32))
    if shape != (h, w):
        it.resize_tensor_input(inp, [1, h, w, 3])
        it.allocate_tensors()
        shape = (h, w)
    x = np.asarray(im.resize((w, h), Image.BOX), np.float32)[None] / 255.0
    t = time.time()
    it.set_tensor(inp, x)
    it.invoke()
    ts.append(time.time() - t)
    outs = [it.get_tensor(d["index"]) for d in it.get_output_details()]
    raw = next(o for o in outs if o.size == w * h).reshape(h, w).astype(np.float32)
    summ = next(o for o in outs if o.size == 576).reshape(576).astype(np.float32)
    if not os.path.exists(os.path.join(out, base + ".npy")):
        np.save(os.path.join(out, base + ".npy"), raw)
    np.save(dst, summ)
    if k % 200 == 0:
        print(out, k, len(names), w, h, flush=True)
print(out, "done", len(names), "median ms", 1000 * float(np.median(ts)) if ts else 0, flush=True)
