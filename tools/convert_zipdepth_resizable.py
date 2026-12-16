#!/usr/bin/env python3
#
# Builds app/src/main/assets/zipdepth_resizable_fp16.tflite: ZipDepth (MIT,
# Copyright (c) 2026 Fabio Tosi, https://github.com/fabiotosi92/ZipDepth) as
# one export the app resizes at run time to any input that is a multiple of
# 32 on both sides, so the depth input can keep the picture's own shape and
# take any short side, the way iw3 feeds its depth models.
#
# The fixed size exports of convert_zipdepth.py cannot be resized: the repo's
# exporter and onnx2tf write the input size into the graph wherever a layer
# names a size (the cross scale's nearest upsample, the decoder's bilinear
# upsamples, the strip pools' copies, the convex head's replicate pad). Here
# every one of those is restated in ops whose output size follows their
# input and nothing else, each checked against the original in torch:
#   - nearest x2: the map four times over on the channel axis and one
#     DEPTH_TO_SPACE in DCR order
#   - bilinear x2 (half pixel, edge clamped, as F.interpolate): the four
#     output phases as fixed 3x3 depthwise convolutions with zero padding,
#     each divided by the same convolution of a map of ones, which is what
#     clamping the edge comes to, then one DEPTH_TO_SPACE
#   - the strip pools: the row means added to a zero map of the input's size
#     before the column means, so no add broadcasts on both sides; zero and
#     one maps come from 1x1 convolutions with zero weights, since x * 0 is
#     folded into a constant of the export size
#   - the convex head's replicate pad: shifts by fixed one hot convolutions,
#     each topped up with the centre where the shift ran off the edge
#   - the output keeps its channel axis, 1xHxWx1, since dropping it is a
#     reshape to a fixed size
# The graph is exported at BASE_W x BASE_H, the size a fresh interpreter has
# before the app resizes it.
#
# check_resize() then resizes the tflite on the desktop to sizes of several
# shapes and compares each with the torch model run at that size, so a
# size baked in anywhere shows as an error or a mismatch.
#
#   ./venv/bin/python tools/convert_zipdepth_resizable.py
#
# Round 12 test 2: ZIPDEPTH_WEIGHTS=<state dict .pt> loads fine-tuned weights
# (tools/round12/finetune_zip.py saves the FUSED model's state dict) over the
# fused checkpoint and ZIPDEPTH_ASSET=<path> writes the export elsewhere, e.g.
#   ZIPDEPTH_WEIGHTS=run1/zipdepth_anime.pt \
#   ZIPDEPTH_ASSET=app/src/main/assets/zipdepth_anime_fp16.tflite ./venv/bin/python ...

import os
import sys
import types

BASE_W, BASE_H = 384, 384
sys.argv = [sys.argv[0], "--width", str(BASE_W), "--height", str(BASE_H)]
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import torch  # noqa: E402
import torch.nn.functional as F  # noqa: E402

import convert_zipdepth as cz  # noqa: E402
from convert_common import BUILD_DIR, fold, run_onnx2tf  # noqa: E402

ASSET = os.environ.get("ZIPDEPTH_ASSET") or os.path.join(cz.ASSET_DIR, "zipdepth_resizable_fp16.tflite")
WEIGHTS = os.environ.get("ZIPDEPTH_WEIGHTS")
ONNX = os.path.join(BUILD_DIR, "zipdepth_resizable.onnx")
FOLDED = os.path.join(BUILD_DIR, "zipdepth_resizable_folded.onnx")
OUT_DIR = os.path.join(BUILD_DIR, "zipdepth_resizable_tf_out")
# Width x height pairs the desktop check resizes to: 16:9, 4:3, 1:1, 21:9,
# portrait and a large one
# The picture summary's length (round 12)
SUMMARY = 576
CHECK_SIZES = ((512, 288), (512, 384), (384, 384), (896, 384), (288, 512),
               (1024, 576), (128, 64))


def dcr_eager(x, block=2):
    b, c, h, w = x.shape
    c //= block * block
    x = x.view(b, block, block, c, h, w).permute(0, 3, 4, 1, 5, 2)
    return x.reshape(b, c, h * block, w * block)


class DepthToSpaceDcr(torch.autograd.Function):
    """DepthToSpace in DCR order: input channel (dy * 2 + dx) * C + c."""

    @staticmethod
    def forward(ctx, x):
        return dcr_eager(x)

    @staticmethod
    def symbolic(g, x):
        return g.op("DepthToSpace", x, blocksize_i=2, mode_s="DCR")


def dcr(x):
    return DepthToSpaceDcr.apply(x)


def nearest2(x):
    return dcr(torch.cat([x, x, x, x], 1))


def ones_like_map(x):
    """
    A one channel map of ones the size of x, from x so no size is named: a
    1x1 convolution with zero weights and a bias of one. x * 0 + 1 is folded
    into a constant of the export size by the converters.
    """
    w = torch.zeros(1, x.shape[1], 1, 1, dtype=x.dtype)
    return F.conv2d(x, w, torch.ones(1, dtype=x.dtype))


def zeros_like_map(x):
    """x's shape in zeros, as a depthwise 1x1 convolution with zero weights."""
    c = x.shape[1]
    return F.conv2d(x, torch.zeros(c, 1, 1, 1, dtype=x.dtype), groups=c)


_PHASE = (torch.tensor([0.25, 0.75, 0.0]), torch.tensor([0.0, 0.75, 0.25]))


def bilinear2(x):
    """F.interpolate(x, scale_factor=2, mode='bilinear', align_corners=False)."""
    c = x.shape[1]
    ones = ones_like_map(x)
    parts = []
    for dy in (0, 1):
        for dx in (0, 1):
            k = torch.outer(_PHASE[dy], _PHASE[dx]).to(x.dtype)
            num = F.conv2d(x, k.expand(c, 1, 3, 3).contiguous(), padding=1, groups=c)
            den = F.conv2d(ones, k.view(1, 1, 3, 3), padding=1)
            parts.append(num / den)
    return dcr(torch.cat(parts, 1))


def _shift(x, dy, dx):
    """x moved so out[i, j] = x[i + dy, j + dx], zero past the edge."""
    k = torch.zeros(1, 1, 3, 3, dtype=x.dtype)
    k[0, 0, 1 + dy, 1 + dx] = 1.0
    return F.conv2d(x, k, padding=1)


def clamp_shift(x, dy, dx):
    """x[clamp(i + dy), clamp(j + dx)] for a one channel x, |dy|, |dx| <= 1."""
    ones = ones_like_map(x)
    if dy:
        x = _shift(x, dy, 0) + (1.0 - _shift(ones, dy, 0)) * x
    if dx:
        x = _shift(x, 0, dx) + (1.0 - _shift(ones, 0, dx)) * x
    return x


def patch_resizable(model):
    """Every layer that names a size, restated so its size follows its input."""
    for m in model.modules():
        name = type(m).__name__
        if name == "StripPoolingAttention":
            def strip(self_m, x):
                rows = x.mean(3, keepdim=True)
                cols = x.mean(2, keepdim=True)
                return x * self_m.gate_conv((zeros_like_map(x) + rows) + cols)

            m.forward = types.MethodType(strip, m)
        elif name == "GlobalContextBlock":
            def context(self_m, x):
                return x + self_m.transform(x.mean((2, 3), keepdim=True))

            m.forward = types.MethodType(context, m)
        elif name == "MinimalCrossScale":
            def cross(self_m, x_high, x_low):
                lo = nearest2(self_m.low_to_high(x_low))
                hi = F.avg_pool2d(self_m.high_to_low(x_high), 2, 2)
                return x_high + lo * 0.3, x_low + hi * 0.3

            m.forward = types.MethodType(cross, m)
        elif name == "UltraLightFusion":
            def fusion(self_m, x_high, x_low):
                x_low = bilinear2(x_low)
                return self_m.act(self_m.bn(self_m.proj_high(x_high)
                                            + self_m.proj_low(x_low)))

            m.forward = types.MethodType(fusion, m)
        elif name == "FastConvexUpsample" and hasattr(m, "mask_groups"):
            def convex(self_m, feat, depth):
                hidden = self_m.mask_trunk(feat)
                near = [clamp_shift(depth, k // 3 - 1, k % 3 - 1) for k in range(9)]
                near = torch.cat(near, 1)
                parts = [torch.softmax(g(hidden), 1) * near for g in self_m.mask_groups]
                up = F.relu(F.conv2d(torch.cat(parts, 1), self_m.total))
                return dcr(up)

            m.forward = types.MethodType(convex, m)


class Kept(torch.nn.Module):
    """
    RGB in 0..1 in, 1x1xHxW inverse depth out, channel axis kept, and since
    round 12 a second output: the picture summary, the means over the
    picture of the encoder's two deepest feature maps (stage 3 after the
    cross scale, 192 channels, and stage 4 after SPPF and the cross scale,
    384), 1x576x1x1 (1x1x1x576 in the tflite), for the learned range's
    picture aware head (tools/round12). Two MEAN reductions and a
    concatenation; the map is the same as before to the last bit.
    """

    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, x):
        m = self.model
        s_half, feats = m.encoder((x - m.mean) / m.std)
        depth = m.decoder(s_half, feats, x.shape[2:])
        summary = torch.cat([feats[2].mean((2, 3), keepdim=True),
                             feats[3].mean((2, 3), keepdim=True)], 1)
        return depth, summary


def self_check():
    """The restated pieces against the torch ops they replace."""
    x = torch.randn(1, 8, 12, 20)
    up = F.interpolate(x, scale_factor=2, mode="bilinear", align_corners=False)
    print("bilinear2 max abs diff %.3g" % float((bilinear2(x) - up).abs().max()))
    near = F.interpolate(x, scale_factor=2, mode="nearest")
    print("nearest2 max abs diff %.3g" % float((nearest2(x) - near).abs().max()))
    d = torch.randn(1, 1, 7, 9)
    pad = F.pad(d, (1, 1, 1, 1), mode="replicate")
    worst = 0.0
    for k in range(9):
        ref = pad[:, :, k // 3:k // 3 + 7, k % 3:k % 3 + 9]
        worst = max(worst, float((clamp_shift(d, k // 3 - 1, k % 3 - 1) - ref).abs().max()))
    print("clamp_shift max abs diff %.3g" % worst)


def export(model):
    patch_resizable(model)
    dummy = torch.rand(1, 3, BASE_H, BASE_W)
    with torch.no_grad():
        torch.onnx.export(model, dummy, ONNX, input_names=["image"],
                          output_names=["depth", "summary"], opset_version=17,
                          do_constant_folding=True, dynamo=False)


def check_resize(asset, references):
    """The tflite resized to CHECK_SIZES against the torch model at each."""
    import time

    import numpy as np
    import tensorflow as tf
    from PIL import Image

    image = Image.open(cz.EXAMPLE).convert("RGB")
    interpreter = tf.lite.Interpreter(model_path=asset)
    inp = interpreter.get_input_details()[0]["index"]
    ops = {}
    for op in interpreter._get_ops_details():
        ops[op["op_name"]] = ops.get(op["op_name"], 0) + 1
    print("ops: " + ", ".join("%s %d" % (k, ops[k]) for k in sorted(ops)))
    for w, h in CHECK_SIZES:
        start = time.time()
        interpreter.resize_tensor_input(inp, [1, h, w, 3])
        interpreter.allocate_tensors()
        resize_ms = (time.time() - start) * 1000
        arr = np.asarray(image.resize((w, h), Image.BILINEAR), np.float32)[None] / 255.0
        interpreter.set_tensor(inp, arr)
        start = time.time()
        interpreter.invoke()
        run_ms = (time.time() - start) * 1000
        outs = [interpreter.get_tensor(d["index"]) for d in interpreter.get_output_details()]
        out = next(o for o in outs if o.size == w * h)
        summ = [o for o in outs if o.size == SUMMARY]
        line = []
        for name, model in references:
            with torch.no_grad():
                ref = model(torch.from_numpy(arr).permute(0, 3, 1, 2))
            if isinstance(ref, tuple):
                if summ:
                    rs = ref[1].numpy().ravel()
                    line.append("%s summary max rel %.5f" % (
                        name, float(np.abs(rs - summ[0].ravel()).max() / (np.abs(rs).max() + 1e-9))))
                ref = ref[0]
            ref = ref.numpy()
            corr = float(np.corrcoef(ref.ravel(), out.ravel())[0, 1])
            line.append("%s corr %.6f / mad %.5f" % (name, corr,
                                                    float(np.abs(ref.ravel() - out.ravel()).mean())))
        print("%dx%d: outputs %s, resize %.0f ms, run %.0f ms cpu, %s"
              % (w, h, [list(o.shape) for o in outs], resize_ms, run_ms, ", ".join(line)))


def load_weights(model):
    """The fused model with fine-tuned weights over it when ZIPDEPTH_WEIGHTS names some."""
    if WEIGHTS:
        sd = torch.load(WEIGHTS, map_location="cpu", weights_only=True)
        model.load_state_dict(sd, strict=True)
        print("weights from %s (%d tensors)" % (WEIGHTS, len(sd)))
    return model


def main():
    cz.fetch()
    self_check()
    repo = cz.repo_export()
    model = load_weights(cz.load(repo))
    cz.convex_head(model)
    reference = cz.Squeezed(load_weights(cz.load(repo))).eval()
    wrapped = Kept(model).eval()
    export(wrapped)
    folded = fold(ONNX, FOLDED)
    os.replace(run_onnx2tf(folded, OUT_DIR), ASSET)
    print("wrote %s (%d bytes)" % (ASSET, os.path.getsize(ASSET)))
    check_resize(ASSET, [("export", wrapped), ("repo", reference)])
    cz.graph_report(ASSET)


if __name__ == "__main__":
    main()
