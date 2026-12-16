"""Raw maps of a ZipDepth export as the app computes them (short side S, aspect kept, BOX resize, RGB 0..1) for every
picture in some folders, into one npz {picture name: map}. The depth output is the 4-d one (the round 12 export also
gives the 1x1x1x576 summary, which goes into <out>_summary.npz).
  WSL: ~/mlxr/conv/bin/python tflite_maps.py <model.tflite> <out.npz> <short> <img dir> [...]
"""
import os
import sys

import numpy as np
from PIL import Image

model, out, short, dirs = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4:]
import tensorflow as tf  # noqa: E402

it = tf.lite.Interpreter(model_path=model, num_threads=8)
inp = it.get_input_details()[0]["index"]
shape = None
maps, sums = {}, {}
for d in dirs:
    for f in sorted(os.listdir(d)):
        if not f.lower().endswith((".png", ".jpg", ".jpeg")):
            continue
        im = Image.open(os.path.join(d, f)).convert("RGB")
        w0, h0 = im.size
        if w0 >= h0:
            h, w = short, min(4 * short, max(32, int(round(short * w0 / h0 / 32.0)) * 32))
        else:
            w, h = short, min(4 * short, max(32, int(round(short * h0 / w0 / 32.0)) * 32))
        if shape != (h, w):
            it.resize_tensor_input(inp, [1, h, w, 3])
            it.allocate_tensors()
            shape = (h, w)
        it.set_tensor(inp, np.asarray(im.resize((w, h), Image.BOX), np.float32)[None] / 255.0)
        it.invoke()
        for o in it.get_output_details():
            v = it.get_tensor(o["index"])
            if v.size == h * w:
                maps[os.path.splitext(f)[0]] = v.reshape(h, w).astype(np.float32)
            else:
                sums[os.path.splitext(f)[0]] = v.reshape(-1).astype(np.float32)
np.savez(out, **maps)
if sums:
    np.savez(out[:-4] + "_summary.npz", **sums)
print(out, len(maps), "maps", flush=True)
