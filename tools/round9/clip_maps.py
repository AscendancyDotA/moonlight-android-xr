#!/usr/bin/env python3
#
# Round 9's jitter and lag check, first half: short clips made from still
# pictures the way a stream would hand them to the depth model, each frame a
# JPEG round trip at a wandering quality plus a level of noise, box filtered
# down to the depth input and run through the shipped ZipDepth export on the
# CPU. Four clips, all at the depth rate the owner had (20 maps a second):
#
#   still  the picture standing still (round 7's clip)
#   pan    the picture panning slowly, a crop window sliding across it
#   step   the picture still, then an object appearing in it and staying
#          (no cut: most of the frame is unchanged), for the frames until a
#          filter has followed 90 % of a real change
#   move   the object crossing the picture at a steady pace, for how much of
#          its edge a filter still owes one map later
#
# The raw maps go to <out>/<clip>_raw.f32 (N x H x W float32, top row first)
# and the guides to <out>/<clip>_guide.u8 (N x H x W x 4, bottom row first),
# the shape and the step's frame and object box to <out>/<clip>_shape.txt,
# which tools/round9/steady.c reads.
#
#   python tools/round9/clip_maps.py <out> <background.png> <object.png>
#       [--n 60] [--short 288] [--pan 1.5] [--move 6]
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
    out, bg_path, obj_path = sys.argv[1], sys.argv[2], sys.argv[3]
    n = arg("--n", 60)
    short = arg("--short", 288)
    pan = arg("--pan", 1.5)       # source px a frame at 1920 wide
    move = arg("--move", 6.0)     # source px a frame
    os.makedirs(out, exist_ok=True)

    W0, H0 = 1920, 1080
    bg = Image.open(bg_path).convert("RGB")
    # Wide enough for the whole pan
    wide = int(W0 + pan * n + 8)
    scale = max(wide / bg.width, H0 / bg.height)
    bg = bg.resize((int(round(bg.width * scale)), int(round(bg.height * scale))), Image.LANCZOS)
    obj = Image.open(obj_path).convert("RGB")
    ow = int(W0 * 0.28)
    oh = int(round(ow * obj.height / obj.width))
    oh = min(oh, int(H0 * 0.6))
    obj = obj.resize((ow, oh), Image.LANCZOS)
    # A soft edged mask, so the object reads as a thing in the scene
    mask = Image.new("L", (ow, oh), 0)
    m = np.zeros((oh, ow), np.float32)
    yy, xx = np.mgrid[0:oh, 0:ow]
    m = np.clip(np.minimum.reduce([xx, yy, ow - 1 - xx, oh - 1 - yy]) / 6.0, 0, 1)
    mask = Image.fromarray((m * 255).astype(np.uint8))

    h = short
    w = max(32, int(round(short * W0 / H0 / 32.0)) * 32)

    import tensorflow as tf
    it = tf.lite.Interpreter(model_path=MODEL, num_threads=4)
    inp = it.get_input_details()[0]["index"]
    it.resize_tensor_input(inp, [1, h, w, 3])
    it.allocate_tensors()
    outi = it.get_output_details()[0]["index"]

    step_at = n // 2
    oy = int(H0 * 0.35)
    ox_step = int(W0 * 0.36)

    def frame(clip, i):
        if clip == "pan":
            x0 = int(round(i * pan))
            return bg.crop((x0, 0, x0 + W0, H0))
        base = bg.crop((0, 0, W0, H0)).copy()
        if clip == "step" and i >= step_at:
            base.paste(obj, (ox_step, oy), mask)
        if clip == "move":
            x = int(round(W0 * 0.05 + i * move))
            base.paste(obj, (x, oy), mask)
        return base

    for clip in ("still", "pan", "step", "move"):
        rng = np.random.default_rng(9)
        raws = np.zeros((n, h, w), np.float32)
        guides = np.zeros((n, h, w, 4), np.uint8)
        for i in range(n):
            src = frame(clip, i)
            buf = io.BytesIO()
            src.save(buf, "JPEG", quality=int(rng.integers(84, 93)))
            f = np.asarray(Image.open(buf).convert("RGB"), np.float32)
            f = np.clip(f + rng.normal(0.0, 1.0, f.shape), 0, 255).astype(np.uint8)
            small = Image.fromarray(f).resize((w, h), Image.BOX)
            x = np.asarray(small, np.float32)[None] / 255.0
            it.set_tensor(inp, x)
            it.invoke()
            raws[i] = it.get_tensor(outi).reshape(h, w)
            g = np.asarray(small, np.uint8)[::-1]
            guides[i, :, :, :3] = g
            guides[i, :, :, 3] = 255
        raws.tofile(os.path.join(out, f"{clip}_raw.f32"))
        guides.tofile(os.path.join(out, f"{clip}_guide.u8"))
        # The step's object box in map texels, top row first
        bx0 = int(ox_step * w / W0); by0 = int(oy * h / H0)
        bx1 = int((ox_step + ow) * w / W0); by1 = int((oy + oh) * h / H0)
        with open(os.path.join(out, f"{clip}_shape.txt"), "w") as fh:
            fh.write(f"{n} {w} {h} {step_at} {bx0} {by0} {bx1} {by1}\n")
        lo, hi = np.percentile(raws.mean(0), [2, 98])
        print(f"{clip}: {n} maps {w}x{h}, raw per pixel std {raws.std(0).mean() / (hi - lo) * 100:.3f}% "
              f"of the range", flush=True)


if __name__ == "__main__":
    main()
