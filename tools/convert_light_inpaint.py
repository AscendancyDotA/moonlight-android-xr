#!/usr/bin/env python3
#
# Builds app/src/main/assets/light_inpaint_v1_fp16.tflite: iw3's light masked
# inpainting network light_inpaint_v1 (nunif, MIT, Copyright (c) 2019-2023
# nagadomi, https://github.com/nagadomi/nunif, iw3/models/light_inpaint_v1.py,
# weights iw3_light_inpaint_v1_20250919.pth from the nunif releases) as one
# export the app resizes at run time to any input that is a multiple of 64 on
# both sides.
#
# The network is restated here in TensorFlow, NHWC, from its weights, with
# the hole mask handling iw3 does around it inside the graph, so the app only
# hands it the warped eye and its hole mask:
#   input  1 x H x W x 4: the warped eye in RGB 0..1 and the hole mask 0/1,
#          the left eye mirrored, as iw3 mirrors it (the net knows right eye
#          holes only)
#   output 1 x H x W x 4: the eye with its holes filled, RGB 0..1, the
#          network's picture blended in over iw3's soft (15 tap) hole mask,
#          and that soft mask, which tells the app where the fill is the
#          network's and so where it may take it
# What iw3 does, in order (ForwardInpaintImage.preprocess_mask, then
# LightInpaintV1.infer): close the mask (dilate twice, erode twice, 3x3, plus
# the mask itself), blank the eye in it, soften it with a 15 tap gaussian on
# replicated edges, run the net on 2x - 1 and blend. iw3 pads by 64 to a
# multiple of 64 inside forward(); here the caller pads (edge replicated).
#
# Only ops the GPU delegate of LiteRT 1.4 takes: no SPLIT (the gMLP's and the
# GLU's halves are projections of their own), which on the emulator cut the
# graph after 50 of its 403 ops.
#
# Sizes: every op's output size follows its input, apart from the window
# reshapes of the gMLP blocks. Their spatial mixing is a 256 (16x16) or 64
# (8x8) token matrix per window. It runs as SPACE_TO_DEPTH, a reshape to
# [1, -1, tokens, channels] (size free), a transpose, a 1x1 convolution over
# the tokens and back; the way back to [1, rows, cols, ...] names the window
# grid. The app rewrites those grids in the flatbuffer before it makes an
# interpreter (ModelShape.rewriteRuns, the same as the input's shape), for
# which the export is written at BASE_W x BASE_H, whose grids (5x11 and,
# with the shifted windows' half window of padding, 6x12) occur nowhere else.
# rewrite() below does the same on the desktop, and check() compares the
# rewritten tflite at several sizes with the restatement in TF and with
# iw3's own torch outputs written by the reference script.
#
#   python tools/convert_light_inpaint.py [--check <dir with caseN.npz>]

import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from convert_common import BUILD_DIR, download  # noqa: E402

ASSET = "app/src/main/assets/light_inpaint_v1_fp16.tflite"
PTH_URL = "https://github.com/nagadomi/nunif/releases/download/0.0.0/iw3_light_inpaint_v1_20250919.pth"
PTH = os.path.join(BUILD_DIR, "iw3_light_inpaint_v1_20250919.pth")
PTH_BYTES = 9070711
PTH_SHA256 = "8b1a85df321ede3ea45d0b37a7f2c509e941687c062e1d584aab8808c253db6d"

BASE_W, BASE_H = 704, 320
MOD = 64
C = 96
EPS = 1e-5


def grid_runs(w, h):
    """
    The int32 runs naming a window grid for an input of w x h, as the app
    rewrites them: the vector length (4 in a shape, 16 bytes in a buffer),
    then 1, rows, cols and the flattened window's channels.
    """
    runs = []
    for k in (256 * 2 * C, 64 * 4 * C):
        for extra in (0, 1):
            for length in (4, 16):
                runs.append([length, 1, h // MOD + extra, w // MOD + extra, k])
    return runs


def rewrite(model, w, h):
    """ModelShape.setInputSize + rewriteRuns on bytes, as the app does."""
    b = bytearray(model)
    a = np.frombuffer(b, dtype="<i4", count=len(b) // 4)
    pairs = [([4, 1, BASE_H, BASE_W, 4], [4, 1, h, w, 4])]
    pairs += list(zip(grid_runs(BASE_W, BASE_H), grid_runs(w, h)))
    found = 0
    out = a.copy()
    for src, dst in pairs:
        n = len(src)
        hits = np.ones(len(a) - n + 1, bool)
        for i, v in enumerate(src):
            hits &= a[i:len(a) - n + 1 + i] == v
        for at in np.nonzero(hits)[0]:
            out[at:at + n] = dst
            found += 1
    return out.astype("<i4").tobytes() + bytes(b[len(a) * 4:]), found


# ---- weights

def load_weights():
    import torch

    download(PTH_URL, PTH, PTH_BYTES, PTH_SHA256)
    ck = torch.load(PTH, map_location="cpu", weights_only=True)
    sd = ck.get("state_dict", ck) if isinstance(ck, dict) else ck
    return {k: v.float().numpy() for k, v in sd.items()}


def gaussian15():
    k = 15
    sigma = k * 0.15 + 0.35
    x = np.linspace(-(k - 1) * 0.5, (k - 1) * 0.5, k)
    g = np.exp(-0.5 * (x / sigma) ** 2)
    return (g / g.sum()).astype(np.float32)


class Weights:
    """The torch weights in TF layouts, pixel (un)shuffles moved into them."""

    def __init__(self, sd):
        self.sd = sd

    def conv(self, name, out_perm=None, in_perm=None):
        w = self.sd[name + ".weight"]  # out, in, kh, kw
        b = self.sd.get(name + ".bias")
        if in_perm is not None:
            w = w[:, in_perm]
        if out_perm is not None:
            w = w[out_perm]
            b = b[out_perm] if b is not None else None
        return np.ascontiguousarray(w.transpose(2, 3, 1, 0)), b

    def linear(self, name):
        return np.ascontiguousarray(self.sd[name + ".weight"].T), self.sd[name + ".bias"]

    def get(self, name):
        return self.sd[name]


def shuffle_perm(c, s):
    """TF channel (p * c + ch) takes torch channel (ch * s * s + p)."""
    return np.array([ch * s * s + p for p in range(s * s) for ch in range(c)])


# ---- the network in TF

def build(weights):
    import tensorflow as tf

    W = Weights(weights)
    blur = gaussian15()

    def conv(x, kb, stride=1, padding="VALID"):
        k, b = kb
        y = tf.nn.conv2d(x, k, stride, padding)
        return y + b if b is not None else y

    def dense(x, kb):
        k, b = kb
        return conv(x, (k[None, None], b))

    def rep_pad(x, n, axis):
        """Edge replicated padding by n along axis 1 or 2."""
        if axis == 1:
            first, last = x[:, :1], x[:, -1:]
        else:
            first, last = x[:, :, :1], x[:, :, -1:]
        return tf.concat([first] * n + [x] + [last] * n, axis)

    def rep_pad1(x):
        return rep_pad(rep_pad(x, 1, 2), 1, 1)

    def layer_norm(x, w):
        m = tf.reduce_mean(x, -1, keepdims=True)
        d = x - m
        v = tf.reduce_mean(d * d, -1, keepdims=True)
        return d * tf.math.rsqrt(v + EPS) * w

    def spatial(v, ws, w, b, grid):
        """Every window's tokens mixed by w (tokens x tokens) plus b, per channel."""
        p = ws * ws
        d = v.shape[-1]
        s = tf.nn.space_to_depth(v, ws)
        r = tf.reshape(s, [1, -1, p, d])
        t = tf.transpose(r, [0, 1, 3, 2])
        t = tf.nn.conv2d(t, np.ascontiguousarray(w.T)[None, None], 1, "VALID") + b
        r = tf.transpose(t, [0, 1, 3, 2])
        s = tf.reshape(r, [1, grid[0], grid[1], p * d])
        return tf.nn.depth_to_space(s, ws)

    def gmlp_block(x, name, ws, shift, size):
        g = name + ".gmlp.gmlp."
        h, w_ = size
        y = x
        half = ws // 2
        if shift:
            y = tf.pad(y, [[0, 0], [half, half], [half, half], [0, 0]])
            h, w_ = h + ws, w_ + ws
        shortcut = y
        t = layer_norm(y, W.get(name + ".norm1.weight"))
        # proj_in's two halves as two projections: the GPU delegate takes no
        # SPLIT
        k, b = W.linear(g + "proj_in")
        mid = k.shape[1] // 2
        u = tf.nn.gelu(dense(t, (k[:, :mid], b[:mid])), approximate=False)
        v = tf.nn.gelu(dense(t, (k[:, mid:], b[mid:])), approximate=False)
        v = layer_norm(v, W.get(name + ".norm2.weight"))
        v = spatial(v, ws, W.get(g + "proj_spatial.weight")[:, :, 0], W.get(g + "proj_spatial.bias"),
                    (h // ws, w_ // ws))
        y = dense(u * v, W.linear(g + "proj_out")) + shortcut
        if shift:
            y = y[:, half:-half, half:-half]
        x = x + y
        k, b = W.conv(name + ".glu_conv.w1")
        mid = k.shape[3] // 2
        a = conv(x, (k[..., :mid], b[:mid]))
        gate = conv(x, (k[..., mid:], b[mid:]))
        t = rep_pad1(a * tf.sigmoid(gate))
        return x + conv(t, W.conv(name + ".glu_conv.w2"))

    def net(rgba, h, w):
        rgb, m0 = rgba[..., :3], rgba[..., 3:4]
        m = m0
        for _ in range(2):
            m = tf.nn.max_pool2d(m, 3, 1, "SAME")
        for _ in range(2):
            m = -tf.nn.max_pool2d(-m, 3, 1, "SAME")
        m = tf.clip_by_value(m + m0, 0.0, 1.0)
        x = rgb * (1.0 - m)
        mb = conv(rep_pad(m, 7, 2), (blur.reshape(1, 15, 1, 1), None))
        mb = conv(rep_pad(mb, 7, 1), (blur.reshape(15, 1, 1, 1), None))
        mb = tf.clip_by_value(mb + m, 0.0, 1.0)

        y = tf.nn.space_to_depth(x * 2.0 - 1.0, 4)
        y = tf.nn.leaky_relu(conv(y, W.conv("patch.0", in_perm=shuffle_perm(3, 4))), 0.2)
        low = tf.nn.max_pool2d(mb, 4, 4, "VALID")
        low = tf.clip_by_value((low - 0.99) * 1e4, 0.0, 1.0)
        bias = W.get("mask_bias").reshape(1, 1, 1, C)
        y = y * (1.0 - low) + bias * low

        h4, w4 = h // 4, w // 4
        x1 = gmlp_block(y, "enc1", 16, True, (h4, w4))
        x2 = conv(x1, W.conv("down"), stride=2)
        for i, shift in enumerate((False, True, False, True)):
            x2 = gmlp_block(x2, "enc2.%d" % i, 8, shift, (h4 // 2, w4 // 2))
        x2 = tf.nn.depth_to_space(conv(x2, W.conv("up", out_perm=shuffle_perm(C, 2))), 2)
        y = gmlp_block(x1 + x2, "dec1", 16, False, (h4, w4))
        y = conv(rep_pad1(y), W.conv("to_image.1", out_perm=shuffle_perm(3, 4)))
        y = tf.nn.depth_to_space(y, 4)
        return tf.concat([tf.clip_by_value(x * (1.0 - mb) + y * mb, 0.0, 1.0), mb], -1)

    return net


def convert(net):
    import tensorflow as tf

    @tf.function(input_signature=[tf.TensorSpec([1, BASE_H, BASE_W, 4], tf.float32, name="image")])
    def fn(rgba):
        return {"filled": net(rgba, BASE_H, BASE_W)}

    conv = tf.lite.TFLiteConverter.from_concrete_functions([fn.get_concrete_function()], fn)
    conv.optimizations = [tf.lite.Optimize.DEFAULT]
    conv.target_spec.supported_types = [tf.float16]
    return conv.convert()


class Lite:
    def __init__(self, model, w, h):
        import tensorflow as tf

        self.model, self.found = rewrite(model, w, h)
        self.it = tf.lite.Interpreter(model_content=self.model, num_threads=4)
        self.it.allocate_tensors()
        self.inp = self.it.get_input_details()[0]
        self.out = self.it.get_output_details()[0]

    def __call__(self, rgba):
        import time

        self.it.set_tensor(self.inp["index"], rgba[None].astype(np.float32))
        start = time.time()
        self.it.invoke()
        ms = (time.time() - start) * 1000
        return self.it.get_tensor(self.out["index"])[0], ms


def psnr(a, b):
    mse = float(((a.astype(np.float64) - b) ** 2).mean())
    return 99.0 if mse == 0 else 10 * np.log10(1.0 / mse)


def compare(a, b, mask):
    """corr and PSNR over the whole eye and inside the closed hole."""
    whole = psnr(a, b)
    sel = mask > 0
    corr = float(np.corrcoef(a[sel].ravel(), b[sel].ravel())[0, 1]) if sel.sum() > 8 else 1.0
    inside = psnr(a[sel], b[sel]) if sel.any() else 99.0
    return "PSNR %.1f dB, hole PSNR %.1f dB, hole corr %.5f" % (whole, inside, corr)


def check(model, net, case_dir):
    import tensorflow as tf

    report = []
    names = sorted(n for n in os.listdir(case_dir) if n.startswith("case") and n.endswith(".npz"))
    for name in names:
        c = np.load(os.path.join(case_dir, name))
        eye, mask = c["eye"], c["mask"]
        h, w = mask.shape
        rgba = np.concatenate([np.clip(eye, 0, 1), mask[..., None]], -1).astype(np.float32)
        eager = net(tf.constant(rgba[None]), h, w).numpy()[0][..., :3]
        lite = Lite(model, w, h)
        lite(rgba)
        runs = [lite(rgba) for _ in range(3)]
        out, ms = runs[0][0][..., :3], min(r[1] for r in runs)
        line = ("%s %dx%d (%d runs rewritten): TF vs iw3 exact: %s | tflite vs iw3 exact: %s | tflite vs iw3 "
                "infer (its extra 64 pad): %s | cpu %.0f ms (XNNPACK, 4 threads)"
                % (name, w, h, lite.found, compare(eager, c["ref_exact"], mask), compare(out, c["ref_exact"], mask),
                   compare(out, c["ref_infer"], mask), ms))
        print(line)
        report.append(line)
    return report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", help="dir with caseN.npz from the iw3 reference script")
    ap.add_argument("--no-convert", action="store_true")
    args = ap.parse_args()
    net = build(load_weights())
    if not args.no_convert:
        model = convert(net)
        with open(ASSET, "wb") as f:
            f.write(model)
        print("wrote %s (%d bytes)" % (ASSET, len(model)))
    with open(ASSET, "rb") as f:
        model = f.read()
    import tensorflow as tf

    it = tf.lite.Interpreter(model_content=model)
    ops = {}
    for op in it._get_ops_details():
        ops[op["op_name"]] = ops.get(op["op_name"], 0) + 1
    print("ops: " + ", ".join("%s %d" % (k, ops[k]) for k in sorted(ops)))
    if args.check:
        check(model, net, args.check)


if __name__ == "__main__":
    main()
