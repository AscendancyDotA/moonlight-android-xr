#!/usr/bin/env python3
#
# Round 11's jitter root search, the model half. For one picture at each
# depth input short side it answers, with numbers:
#
#   repeat     the bit identical input tensor twice through the shipped
#              LiteRT export on XNNPACK (the app's CPU route): max |diff|
#   threads    the same tensor on 1 and on 4 threads: max |diff|
#   fp16       ZipDepth in torch with every layer's output rounded to fp16
#              (what the GPU delegate's fp16 storage does to it) against
#              fp32, as a share of the map's 2..98 % span
#   lsb        how far the fp32 output moves when the 8 bit input moves by
#              the least it can (each texel moved by -1, 0 or +1 at random), the model's own gain from input noise to depth noise
#   peak       the largest activation and the largest sum any mean
#              reduction makes, against fp16's 65504
#
# All shares are of the map's own 2..98 % span, the way still_maps.py and
# the Steady page measure.
#
#   python tools/round11/determinism.py <picture> [--sizes 320,384,448,512,576]
import os
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
MODEL = os.path.join(ROOT, "app/src/main/assets/zipdepth_resizable_fp16.tflite")


def arg(name, default):
    if name in sys.argv:
        return type(default)(sys.argv[sys.argv.index(name) + 1])
    return default


def span(m):
    lo, hi = np.percentile(m, [2, 98])
    return max(hi - lo, 1e-9)


def tflite(threads):
    import tensorflow as tf
    return tf.lite.Interpreter(model_path=MODEL, num_threads=threads)


def run_tfl(it, x):
    inp = it.get_input_details()[0]["index"]
    h, w = x.shape[1:3]
    if list(it.get_input_details()[0]["shape"]) != [1, h, w, 3]:
        it.resize_tensor_input(inp, [1, h, w, 3])
        it.allocate_tensors()
    it.set_tensor(inp, x)
    it.invoke()
    return it.get_tensor(it.get_output_details()[0]["index"]).reshape(h, w).copy()


def torch_model():
    saved = sys.argv
    sys.argv = [saved[0]]
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    os.chdir(ROOT)
    import convert_zipdepth as cz
    sys.argv = saved
    repo = cz.repo_export()
    model = cz.load(repo)
    return cz.Squeezed(model).eval()


class Fp16Storage:
    """Rounds every leaf module's output to fp16 and records the peaks."""

    def __init__(self, model, on):
        import torch
        self.on = on
        self.peak = 0.0
        self.mean_peak = 0.0
        self.handles = []
        for m in model.modules():
            if len(list(m.children())) == 0:
                self.handles.append(m.register_forward_hook(self.hook))
        self.orig_mean = torch.Tensor.mean
        me = self

        def mean(t, *a, **k):
            out = me.orig_mean(t, *a, **k)
            n = t.numel() / max(out.numel(), 1)
            me.mean_peak = max(me.mean_peak, float(out.abs().max()) * n)
            return out.half().float() if me.on else out
        torch.Tensor.mean = mean

    def hook(self, mod, inp, out):
        if isinstance(out, tuple):
            return None
        self.peak = max(self.peak, float(out.detach().abs().max()))
        if self.on:
            return out.half().float()
        return None

    def close(self):
        import torch
        for h in self.handles:
            h.remove()
        torch.Tensor.mean = self.orig_mean


def main():
    import torch
    pic = sys.argv[1]
    sizes = [int(s) for s in arg("--sizes", "320,384,448,512,576").split(",")]
    src = Image.open(pic).convert("RGB")
    w0, h0 = src.size
    t4 = tflite(4)
    t1 = tflite(1)
    model = torch_model()
    rng = np.random.default_rng(3)
    print(f"{os.path.basename(pic)}: shares of the map's 2..98 % span")
    print("short  WxH     | repeat max | 1 vs 4 thr | fp16 vs fp32 mean  p99   max | 1 LSB mean  p99 "
          "| peak act  peak mean-sum")
    for s in sizes:
        h = s
        w = max(32, int(round(s * w0 / h0 / 32.0)) * 32)
        small = src.resize((w, h), Image.BOX)
        x8 = np.asarray(small, np.float32)
        x = x8[None] / 255.0
        a = run_tfl(t4, x)
        b = run_tfl(t4, x)
        c = run_tfl(t1, x)
        sp = span(a)
        rep = np.abs(a - b).max() / sp
        thr = np.abs(a - c).max() / sp
        xt = torch.from_numpy(x).permute(0, 3, 1, 2).contiguous()
        with torch.no_grad():
            f = Fp16Storage(model, False)
            ref = model(xt).numpy().reshape(h, w)
            peak, mpeak = f.peak, f.mean_peak
            f.close()
            f = Fp16Storage(model, True)
            half = model(xt.half().float()).numpy().reshape(h, w)
            f.close()
            # One LSB: each value moved by -1, 0 or +1 at random
            xn = np.clip(x8 + rng.integers(-1, 2, x8.shape), 0, 255)[None] / 255.0
            noisy = model(torch.from_numpy(xn.astype(np.float32)).permute(0, 3, 1, 2)).numpy().reshape(h, w)
        sr = span(ref)
        d16 = np.abs(half - ref) / sr
        dl = np.abs(noisy - ref) / sr
        print(f"{s:5d} {w:4d}x{h:<4d} | {rep:9.2e}  | {thr:9.2e}  | {d16.mean() * 100:8.4f}% "
              f"{np.percentile(d16, 99) * 100:6.3f}% {d16.max() * 100:6.3f}% | {dl.mean() * 100:7.4f}% "
              f"{np.percentile(dl, 99) * 100:6.3f}% | {peak:8.1f} {mpeak:12.1f}", flush=True)


if __name__ == "__main__":
    main()
