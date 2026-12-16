"""ZipDepth raw maps as the app computes them (tools/round8/zip_raw.py without the guide copies), for the GT sets.
  WSL: ~/mlxr/conv/bin/python zip.py <repo> <in img dir> <out dir> <short>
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
names = sorted(f for f in os.listdir(src) if f.endswith(".png"))
for k, f in enumerate(names):
    dst = os.path.join(out, f[:-4] + ".npy")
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
    raw = it.get_tensor(it.get_output_details()[0]["index"]).reshape(h, w).astype(np.float32)
    np.save(dst, raw)
    if k % 200 == 0:
        print(out, k, len(names), w, h, flush=True)
print(out, "done", len(names), "median ms", 1000 * float(np.median(ts)) if ts else 0, flush=True)
