#!/usr/bin/env python3
#
# Round 8 lab, first step: every picture in <in-dir> through the shipped
# ZipDepth export on the CPU at the app's input shape (short side --short,
# long side following the picture in steps of 32, box filtered down like the
# capture), the raw output saved as <out-dir>/<name>.npy (float32, top row
# first) beside the RGBA guide the stage thread would see (<name>_guide.npy,
# bottom row first). Skips what is already there.
#   python tools/round8/zip_raw.py <in-dir> <out-dir> [--short 288]
import os
import sys

import numpy as np
from PIL import Image

MODEL = "app/src/main/assets/zipdepth_resizable_fp16.tflite"


def main():
    src, out = sys.argv[1], sys.argv[2]
    short = int(sys.argv[sys.argv.index("--short") + 1]) if "--short" in sys.argv else 288
    os.makedirs(out, exist_ok=True)
    import tensorflow as tf
    it = tf.lite.Interpreter(model_path=MODEL, num_threads=8)
    inp = it.get_input_details()[0]["index"]
    shape = None
    names = sorted(f for f in os.listdir(src) if f.lower().endswith((".jpg", ".png", ".jpeg")))
    for k, f in enumerate(names):
        name = os.path.splitext(f)[0]
        dst = os.path.join(out, name + ".npy")
        if os.path.exists(dst):
            continue
        im = Image.open(os.path.join(src, f)).convert("RGB")
        w0, h0 = im.size
        if w0 >= h0:
            h = short
            w = min(4 * short, max(32, int(round(short * w0 / h0 / 32.0)) * 32))
        else:
            w = short
            h = min(4 * short, max(32, int(round(short * h0 / w0 / 32.0)) * 32))
        if shape != (h, w):
            it.resize_tensor_input(inp, [1, h, w, 3])
            it.allocate_tensors()
            shape = (h, w)
        small = im.resize((w, h), Image.BOX)
        x = np.asarray(small, np.float32)[None] / 255.0
        it.set_tensor(inp, x)
        it.invoke()
        raw = it.get_tensor(it.get_output_details()[0]["index"]).reshape(h, w).astype(np.float32)
        np.save(dst, raw)
        g = np.zeros((h, w, 4), np.uint8)
        g[:, :, :3] = np.asarray(small, np.uint8)[::-1]
        g[:, :, 3] = 255
        np.save(os.path.join(out, name + "_guide.npy"), g)
        if k % 100 == 0:
            print(f"{k}/{len(names)} {name} {w}x{h} raw {raw.min():.3f}..{raw.max():.3f}", flush=True)


if __name__ == "__main__":
    main()
