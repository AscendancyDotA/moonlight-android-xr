#!/usr/bin/env python3
#
# Round 7's jitter check, first half: a still picture sent N times through
# what a still stream gives the depth model. Each copy is the picture as a
# video encoder hands a static screen back (a JPEG round trip at a quality
# that wanders a little plus a level or two of noise, which is what moves
# between two decoded frames of an unchanged desktop), box filtered down to
# the depth input the app uses and run through the shipped ZipDepth export
# on the CPU. The raw maps go to <out>/<name>_raw.f32 (N x H x W float32,
# top row first, like the model output) and the downscaled guides (N x H x W
# x 4 RGBA bytes, bottom row first, like the readback) to <out>/<name>_guide.u8,
# which tools/round7/jitter.c then runs through the stage thread's own
# post-process, the round 6 one and the round 7 one.
#
#   python tools/round7/still_maps.py <out> <picture.png> [name] [--n 40] [--short 288]
import io
import os
import sys

import numpy as np
from PIL import Image

MODEL = "app/src/main/assets/zipdepth_resizable_fp16.tflite"


def arg(name, default):
    if name in sys.argv:
        return type(default)(sys.argv[sys.argv.index(name) + 1])
    return default


def main():
    out = sys.argv[1]
    pic = sys.argv[2]
    name = sys.argv[3] if len(sys.argv) > 3 and not sys.argv[3].startswith("--") else \
        os.path.splitext(os.path.basename(pic))[0]
    n = arg("--n", 40)
    short = arg("--short", 288)
    os.makedirs(out, exist_ok=True)
    src = Image.open(pic).convert("RGB")
    w0, h0 = src.size
    h = short
    w = max(32, int(round(short * w0 / h0 / 32.0)) * 32)

    import tensorflow as tf
    it = tf.lite.Interpreter(model_path=MODEL, num_threads=4)
    inp = it.get_input_details()[0]["index"]
    it.resize_tensor_input(inp, [1, h, w, 3])
    it.allocate_tensors()
    outi = it.get_output_details()[0]["index"]

    rng = np.random.default_rng(7)
    raws = np.zeros((n, h, w), np.float32)
    guides = np.zeros((n, h, w, 4), np.uint8)
    for i in range(n):
        buf = io.BytesIO()
        src.save(buf, "JPEG", quality=int(rng.integers(84, 93)))
        frame = np.asarray(Image.open(buf).convert("RGB"), np.float32)
        frame = np.clip(frame + rng.normal(0.0, 1.0, frame.shape), 0, 255).astype(np.uint8)
        small = Image.fromarray(frame).resize((w, h), Image.BOX)
        x = np.asarray(small, np.float32)[None] / 255.0
        it.set_tensor(inp, x)
        it.invoke()
        raws[i] = it.get_tensor(outi).reshape(h, w)
        g = np.asarray(small, np.uint8)[::-1]
        guides[i, :, :, :3] = g
        guides[i, :, :, 3] = 255
        print(f"{name} map {i + 1}/{n}: raw {raws[i].min():.3f}..{raws[i].max():.3f}", flush=True)
    raws.tofile(os.path.join(out, f"{name}_raw.f32"))
    guides.tofile(os.path.join(out, f"{name}_guide.u8"))
    with open(os.path.join(out, f"{name}_shape.txt"), "w") as f:
        f.write(f"{n} {w} {h}\n")
    # How much the model itself moves on the still picture, before any
    # post-process: per pixel std over the copies, over the per pixel mean's
    # 2..98 span so it reads as a share of the depth range
    lo, hi = np.percentile(raws.mean(0), [2, 98])
    print(f"{name}: {w}x{h}, raw per pixel std {raws.std(0).mean() / (hi - lo) * 100:.3f}% of the range")


if __name__ == "__main__":
    main()
