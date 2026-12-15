#!/usr/bin/env python3
#
# Round 11's input stabiliser check: the clips of tools/round9/clip_maps.py
# (still, pan, step, move: a still picture, a slow pan, an object appearing,
# an object crossing, each frame a JPEG round trip at a wandering quality plus
# a level of noise as a stream hands an unchanged screen back), box filtered
# down to the depth input and, with --hold K, held per texel the way the stage
# thread's depthInputHold does before the model sees it: a texel whose colour
# moved by more than K levels in any channel since what is held, or that has
# such a neighbour within --radius texels, takes the new colour, every other
# keeps the held one. Then the shipped ZipDepth export on the CPU. Output as
# clip_maps.py's, so tools/round9/steady.c and tools/round11/ressweep.c read it.
#
#   python tools/round11/hold_clips.py <out> <background> <object> [--n 60]
#       [--short 288] [--hold 0] [--radius 1] [--clips still,pan,step,move]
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


def grow(m, r):
    if r <= 0:
        return m
    out = m.copy()
    h, w = m.shape
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            ys = slice(max(0, dy), h + min(0, dy))
            yd = slice(max(0, -dy), h + min(0, -dy))
            xs = slice(max(0, dx), w + min(0, dx))
            xd = slice(max(0, -dx), w + min(0, -dx))
            out[yd, xd] |= m[ys, xs]
    return out


def hold_step(held, new, k, r, block=0, mean=0.0):
    """depthInputHold: returns the held input and how many texels took the new colour.

    With block > 0 the decision is per block of block x block texels: a block
    whose mean largest channel change is over mean, or that has a texel over
    k, takes the new colour whole (then grown by r texels)."""
    if held is None or k <= 0:
        return new.copy(), new.shape[0] * new.shape[1]
    d = np.abs(new.astype(np.int16) - held.astype(np.int16)).max(2)
    if block > 0:
        h, w = d.shape
        bh, bw = (h + block - 1) // block, (w + block - 1) // block
        pad = np.zeros((bh * block, bw * block), np.float32)
        pad[:h, :w] = d
        tiles = pad.reshape(bh, block, bw, block)
        bmean = tiles.mean((1, 3))
        bmax = tiles.max((1, 3))
        bmoved = (bmean > mean) | (bmax > k)
        moved = np.repeat(np.repeat(bmoved, block, 0), block, 1)[:h, :w]
        moved = grow(moved, r)
    else:
        moved = grow(d > k, r)
    out = held.copy()
    out[moved] = new[moved]
    return out, int(moved.sum())


def main():
    out, bg_path, obj_path = sys.argv[1], sys.argv[2], sys.argv[3]
    n = arg("--n", 60)
    short = arg("--short", 288)
    k = arg("--hold", 0)
    radius = arg("--radius", 1)
    block = arg("--block", 0)
    bmean = arg("--mean", 0.0)
    clips = arg("--clips", "still,pan,step,move").split(",")
    pan, move = 1.5, 6.0
    os.makedirs(out, exist_ok=True)

    W0, H0 = 1920, 1080
    bg = Image.open(bg_path).convert("RGB")
    wide = int(W0 + pan * n + 8)
    scale = max(wide / bg.width, H0 / bg.height)
    bg = bg.resize((int(round(bg.width * scale)), int(round(bg.height * scale))), Image.LANCZOS)
    obj = Image.open(obj_path).convert("RGB")
    ow = int(W0 * 0.28)
    oh = min(int(round(ow * obj.height / obj.width)), int(H0 * 0.6))
    obj = obj.resize((ow, oh), Image.LANCZOS)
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
            base.paste(obj, (int(round(W0 * 0.05 + i * move)), oy), mask)
        return base

    for clip in clips:
        rng = np.random.default_rng(9)
        raws = np.zeros((n, h, w), np.float32)
        guides = np.zeros((n, h, w, 4), np.uint8)
        held = None
        taken = 0
        for i in range(n):
            buf = io.BytesIO()
            frame(clip, i).save(buf, "JPEG", quality=int(rng.integers(84, 93)))
            f = np.asarray(Image.open(buf).convert("RGB"), np.float32)
            f = np.clip(f + rng.normal(0.0, 1.0, f.shape), 0, 255).astype(np.uint8)
            small = np.asarray(Image.fromarray(f).resize((w, h), Image.BOX), np.uint8)
            held, t = hold_step(held, small, k, radius, block, bmean)
            if i > 0:
                taken += t
            it.set_tensor(inp, held.astype(np.float32)[None] / 255.0)
            it.invoke()
            raws[i] = it.get_tensor(outi).reshape(h, w)
            guides[i, :, :, :3] = held[::-1]
            guides[i, :, :, 3] = 255
        raws.tofile(os.path.join(out, f"{clip}_raw.f32"))
        guides.tofile(os.path.join(out, f"{clip}_guide.u8"))
        bx0 = int(ox_step * w / W0); by0 = int(oy * h / H0)
        bx1 = int((ox_step + ow) * w / W0); by1 = int((oy + oh) * h / H0)
        with open(os.path.join(out, f"{clip}_shape.txt"), "w") as fh:
            fh.write(f"{n} {w} {h} {step_at} {bx0} {by0} {bx1} {by1}\n")
        lo, hi = np.percentile(raws.mean(0), [2, 98])
        print(f"{clip}: {w}x{h} hold {k} r{radius} block {block} mean {bmean}: raw per pixel std "
              f"{raws.std(0).mean() / (hi - lo) * 100:.3f}% of the range, texels taking the new "
              f"colour {taken / ((n - 1) * w * h) * 100:.1f}%", flush=True)


if __name__ == "__main__":
    main()
