#!/usr/bin/env python3
#
# Round 4's desktop check of iw3's inpainting network as a hole fill, on the
# round 3 lab's pictures (a 4:3 photo and a 16:9 Sintel frame, beside this
# script's output with their DA2-L depth as <name>_da2l.npy):
#
#   A. What a run of light_inpaint_v1_fp16.tflite takes on the CPU (XNNPACK,
#      the fallback, and a proxy only: the headset's GPU is not measured
#      here) at short sides of 256, 384 and 512, both shapes, 2 and 4 threads.
#   B. One eye's warp the way the app draws it (round3_lab.warp: occlusion
#      aware gather, edge dilation 2, merged), and crops around the worst
#      disocclusions: the source, the plain warp, round 3's fast Inpaint, and
#      Inpaint (Netz) as the app does it: the eye's plain warp sampled at the
#      network's size with the holes (stretch > 1.6) in alpha, the left eye
#      mirrored, run through the network, and its fill read back in the
#      holes over the fill where its soft mask covers them, at short sides
#      of 256 (the default) and 512.
#
#   python tools/round4_lab.py <dir with the pictures> <out dir>

import os
import sys
import time

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
PICS = sys.argv[1]
OUT = sys.argv[2]
sys.argv = [sys.argv[0], PICS]
import convert_light_inpaint as cl  # noqa: E402
import round3_lab as r3  # noqa: E402

# The network's short sides compared: the default and a larger one
NET_SHORTS = (256, 512)


class Net:
    def __init__(self, threads=4):
        with open(cl.ASSET, "rb") as f:
            self.model = f.read()
        self.threads = threads
        self.cache = {}

    def interpreter(self, w, h):
        import tensorflow as tf

        key = (w, h)
        if key not in self.cache:
            m, found = cl.rewrite(self.model, w, h)
            it = tf.lite.Interpreter(model_content=m, num_threads=self.threads)
            it.allocate_tensors()
            self.cache[key] = it
        return self.cache[key]

    def __call__(self, rgba):
        h, w = rgba.shape[:2]
        pw, ph = cl_pad(w), cl_pad(h)
        x = np.pad(rgba, ((0, ph - h), (0, pw - w), (0, 0)), mode="edge")
        it = self.interpreter(pw, ph)
        it.set_tensor(it.get_input_details()[0]["index"], x[None].astype(np.float32))
        start = time.time()
        it.invoke()
        ms = (time.time() - start) * 1000
        return it.get_tensor(it.get_output_details()[0]["index"])[0][:h, :w], ms


def cl_pad(v):
    return max(64, (v + 63) // 64 * 64)


def bench():
    lines = ["A. CPU (XNNPACK) per run, the GPU fallback; the headset GPU is unknown until tested",
             "   picture  short  network input   2 threads   4 threads"]
    nets = {t: Net(t) for t in (2, 4)}
    for name, aspect in (("16:9", 16 / 9), ("4:3", 4 / 3)):
        for short in (256, 384, 512):
            w = r3.own_shape(short, aspect)[0]
            pw, ph = cl_pad(w), cl_pad(short)
            rng = np.random.default_rng(0)
            x = rng.random((short, w, 4), dtype=np.float32)
            x[..., 3] = x[..., 3] > 0.97
            cells = []
            for t in (2, 4):
                nets[t](x)
                runs = [nets[t](x)[1] for _ in range(5)]
                cells.append("%6.0f ms" % np.median(runs))
            lines.append("   %-7s  %5d  %4dx%-4d (%dx%d)  %s" % (name, short, pw, ph, w, short,
                                                                "   ".join(cells)))
            nets[2].cache.clear()
            nets[4].cache.clear()
    return lines


def sample_at(img, w, h):
    """The full size image read at the centres of a w x h grid, nearest, as the capture does."""
    H, W = img.shape[:2]
    ys = np.clip(((np.arange(h) + 0.5) * H / h).astype(int), 0, H - 1)
    xs = np.clip(((np.arange(w) + 0.5) * W / w).astype(int), 0, W - 1)
    return img[ys][:, xs]


def resize(img, w, h):
    out = [np.asarray(Image.fromarray(img[..., c].astype(np.float32), mode="F").resize(
        (w, h), Image.BILINEAR)) for c in range(img.shape[2])]
    return np.stack(out, -1)


def net_fill(net, rgbf, full, disp, conv, short, left_eye=True):
    """Inpaint (Netz): the eye's plain warp at the network's size, run, and put back."""
    H, W = full.shape
    plain, stretch = r3.warp(rgbf, full, disp, conv, "off", False)
    w, h = r3.own_shape(short, W / H)
    small = sample_at(np.clip(plain, 0, 255) / 255.0, w, h)
    hole = sample_at((stretch > 1.6).astype(np.float32)[..., None], w, h)
    rgba = np.concatenate([small, hole], -1).astype(np.float32)
    if left_eye:
        rgba = rgba[:, ::-1]
    out, ms = net(rgba)
    if left_eye:
        out = out[:, ::-1]
    big = resize(out, W, H)
    fill, _ = r3.warp(rgbf, full, disp, conv, "fill", True)
    # The shader: in the holes, the fill, the network's colour where its soft
    # mask covers them, blended in by the hole weight
    hw = np.where(stretch > 1.6, np.clip((stretch - 1.6) / 1.4, 0, 1), 0.0)
    hw = hw * hw * (3 - 2 * hw)
    a = np.clip((big[..., 3] - 0.05) / 0.45, 0, 1)
    a = a * a * (3 - 2 * a)
    fast_fill = (fill - plain * (1 - hw[..., None])) / np.maximum(hw[..., None], 1e-6)
    fill_col = np.where(hw[..., None] > 1e-6, fast_fill, plain)
    col = fill_col * (1 - a[..., None]) + big[..., :3] * 255.0 * a[..., None]
    return plain * (1 - hw[..., None]) + col * hw[..., None], (w, h), ms, stretch


def boxes(stretch, bw, bh, count):
    """The windows with the most stretched pixels, apart from each other."""
    # worst_box marks stretch > 1.6 itself, so the mask goes in as 2 and 0
    s = (stretch > 1.6).astype(np.float32) * 2.0
    found = []
    for _ in range(count):
        x, y = r3.worst_box(s, bw, bh)
        found.append((x, y))
        s[max(0, y - bh // 2):y + bh + bh // 2, max(0, x - bw // 2):x + bw + bw // 2] = 0
    return found


def compare():
    lines = ["", "B. Crops around the worst gaps (one eye at 1.5 % separation, dilation 2, merged)"]
    net = Net(4)
    for name, aspect in r3.PICTURES:
        rgb = np.asarray(Image.open(os.path.join(PICS, name + ".png")).convert("RGB"))
        H, W = rgb.shape[:2]
        zip_model = r3.Zip()
        ow, oh = r3.own_shape(384, aspect)
        d, _ = zip_model(rgb, ow, oh)
        base = r3.norm01(d)
        full = r3.resize_map(r3.dilate(base.copy(), 2), W, H)
        disp = 0.015 * W
        conv = 0.5
        rgbf = rgb.astype(np.float32)
        reach = abs(disp) * max(conv, 1 - conv) + 2
        levels = r3.inpaint_layer(rgbf, full, reach)
        plain, stretch = r3.warp(rgbf, full, disp, conv, "off", False)
        fast, _ = r3.warp(rgbf, full, disp, conv, "inpaint", True, levels)
        netted = []
        for short in NET_SHORTS:
            out, size, ms, _ = net_fill(net, rgbf, full, disp, conv, short)
            netted.append((out, size))
            lines.append("  %s (%dx%d): network at %dx%d (padded %dx%d), %.0f ms cpu" % (
                name, W, H, size[0], size[1], cl_pad(size[0]), cl_pad(size[1]), ms))
        rows = []
        # The gaps marked red on the plain warp, where every fill acts
        marked = plain.copy()
        marked[stretch > 1.6] = marked[stretch > 1.6] * 0.4 + np.array([255.0, 0, 0]) * 0.6
        for x, y in boxes(stretch, 240, 160, 3):
            def crop(img, text):
                return r3.label(Image.fromarray(np.clip(img[y:y + 160, x:x + 240], 0, 255)
                                                .astype(np.uint8)), text)
            rows.append(r3.row_of([crop(rgbf, "source"), crop(marked, "gaps (red)"),
                                   crop(plain, "plain warp"),
                                   crop(fast, "Inpaint (fast, round 3)")]
                                  + [crop(out, "Inpaint (Netz) %dx%d" % size)
                                     for out, size in netted], 240))
            lines.append("  crop at %d,%d: %.1f %% of it gaps" % (
                x, y, float((stretch[y:y + 160, x:x + 240] > 1.6).mean() * 100)))
        sheet = Image.new("RGB", (max(r.width for r in rows), 244 * len(rows) - 4), (40, 40, 40))
        for i, r in enumerate(rows):
            sheet.paste(r, (0, 244 * i))
        path = os.path.join(OUT, "compare_%s.png" % name)
        sheet.save(path)
        lines.append("  wrote " + path)
    return lines


def main():
    os.makedirs(OUT, exist_ok=True)
    lines = bench() + compare()
    text = "\n".join(lines)
    print(text)
    with open(os.path.join(OUT, "round4_lab.txt"), "w") as f:
        f.write(text + "\n")


if __name__ == "__main__":
    main()
