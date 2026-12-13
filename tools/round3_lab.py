#!/usr/bin/env python3
#
# Round 3's desktop check of the depth input's shape and the edge work, on
# a 4:3 photo (ZipDepth's example, a statue) and a 16:9 cut of a Sintel
# frame (a girl in front of a dragon), both prepared beside this script's
# output by the caller, with Depth Anything V2 Large at iw3's 518 short side
# (aspect kept, iw3's own way) as the reference, written by iw3's venv as
# <name>_da2l.npy.
#
#   A. Stretched into a 16:9 input against the picture's own shape, at the
#      same pixels and at the same short side, each map aligned to the
#      reference by least squares in scale and shift and scored by
#      correlation and mean absolute error over the reference's 2..98 range.
#   B. The warp the app does (occlusion aware gather, no joint bilateral
#      upsample here), with and without iw3's edge dilation and the three
#      hole fills, cropped around the worst disocclusion.
#
# Needs the converter's venv (tensorflow, numpy, pillow):
#   python tools/round3_lab.py <dir with the pictures>
import os
import sys
import time

import numpy as np
from PIL import Image

MODEL = "app/src/main/assets/zipdepth_resizable_fp16.tflite"
OUT = sys.argv[1]
PICTURES = (("statue_4x3", 4.0 / 3.0), ("sintel_16x9", 16.0 / 9.0))
STEP = 32


def round32(v):
    return max(STEP, int(v / STEP + 0.5) * STEP)


def own_shape(short, aspect):
    """DepthInput.forPicture for a landscape picture."""
    return min(round32(short * aspect), 4 * short), short


def same_pixels(pixels, aspect):
    """The picture's shape in multiples of 32 nearest a pixel budget."""
    best = None
    for h in range(STEP, 2000, STEP):
        w = round32(h * aspect)
        cost = abs(w * h - pixels)
        if best is None or cost < best[0]:
            best = (cost, w, h)
    return best[1], best[2]


class Zip:
    def __init__(self):
        import tensorflow as tf
        self.it = tf.lite.Interpreter(model_path=MODEL)
        self.inp = self.it.get_input_details()[0]["index"]

    def __call__(self, rgb, w, h):
        x = np.asarray(Image.fromarray(rgb).resize((w, h), Image.BILINEAR), np.float32)[None] / 255.0
        self.it.resize_tensor_input(self.inp, [1, h, w, 3])
        self.it.allocate_tensors()
        self.it.set_tensor(self.inp, x)
        start = time.time()
        self.it.invoke()
        ms = (time.time() - start) * 1000
        out = self.it.get_tensor(self.it.get_output_details()[0]["index"]).reshape(h, w)
        return out, ms


def resize_map(d, w, h):
    return np.asarray(Image.fromarray(d.astype(np.float32), mode="F").resize((w, h), Image.BILINEAR))


def score(pred, ref):
    p = pred.ravel().astype(np.float64)
    r = ref.ravel().astype(np.float64)
    a = np.vstack([p, np.ones_like(p)]).T
    coef, *_ = np.linalg.lstsq(a, r, rcond=None)
    fit = a @ coef
    lo, hi = np.percentile(r, [2, 98])
    return float(np.corrcoef(fit, r)[0, 1]), float(np.abs(fit - r).mean() / (hi - lo))


def norm01(d):
    lo, hi = np.percentile(d, [2, 98])
    return np.clip((d - lo) / max(hi - lo, 1e-6), 0, 1).astype(np.float32)


def gray(d):
    return Image.fromarray((norm01(d) * 255).astype(np.uint8)).convert("RGB")


def label(img, text):
    from PIL import ImageDraw
    img = img.copy()
    dr = ImageDraw.Draw(img)
    dr.rectangle([0, 0, 8 + 7 * len(text), 16], fill=(0, 0, 0))
    dr.text((4, 2), text, fill=(255, 255, 255))
    return img


def row_of(images, height):
    scaled = [im.resize((int(im.width * height / im.height), height)) for im in images]
    out = Image.new("RGB", (sum(i.width for i in scaled) + 4 * (len(scaled) - 1), height), (40, 40, 40))
    x = 0
    for im in scaled:
        out.paste(im, (x, 0))
        x += im.width + 4
    return out


# ---- iw3's edge dilation (iw3/dilation.py), as xr_depthmap.c ports it

def pool3(d, fn):
    p = np.pad(d, 1, mode="edge")
    out = p[1:-1, 1:-1].copy()
    for dy in (0, 1, 2):
        for dx in (0, 1, 2):
            out = fn(out, p[dy:dy + d.shape[0], dx:dx + d.shape[1]])
    return out


def dilate(d, n):
    k = np.array([[21, 31, 21], [31, 48, 31], [21, 31, 21]], np.float32) / 256.0
    for _ in range(n):
        r = pool3(d, np.maximum) - pool3(d, np.minimum)
        z = np.clip((r - r.mean()) / (r.std() + 1e-6), -3, 3)
        w = (z - z.min()) / (z.max() - z.min() + 1e-6)
        p = np.pad(d, 1, mode="edge")
        g = sum(k[dy, dx] * p[dy:dy + d.shape[0], dx:dx + d.shape[1]]
                for dy in range(3) for dx in range(3))
        d = d * (1 - w) + pool3(g, np.maximum) * w
    return d


# ---- the warp shader, per row on the full frame

def gather(depth, disp, conv):
    """For each pixel the source column whose sample lands here, nearest surface wins."""
    h, w = depth.shape
    xs = np.arange(w, dtype=np.float32)
    span = int(np.ceil(abs(disp) * max(conv, 1 - conv))) + 2
    best_t = np.zeros((h, w), np.float32)
    best_d = np.full((h, w), -1.0, np.float32)
    prev_e = prev_t = prev_d = None
    for t in np.arange(-span, span + 1, dtype=np.float32):
        sx = np.clip(xs + t, 0, w - 1).astype(int)
        d = depth[:, sx]
        e = t + disp * (d - conv)
        if prev_e is not None:
            crossed = (np.sign(e) != np.sign(prev_e)) & (np.abs(e - prev_e) > 1e-6)
            f = np.where(crossed, prev_e / (prev_e - e + 1e-9), 0.0)
            rd = prev_d + f * (d - prev_d)
            take = crossed & (rd > best_d)
            best_t = np.where(take, prev_t + f, best_t)
            best_d = np.where(take, rd, best_d)
        prev_e, prev_t, prev_d = e, t, d
    fallback = best_d < 0
    best_t = np.where(fallback, -disp * (depth - conv), best_t)
    return xs[None, :] + best_t


def sample_rows(img, sx):
    h, w = sx.shape
    sx = np.clip(sx, 0, w - 1)
    x0 = np.floor(sx).astype(int)
    x1 = np.clip(x0 + 1, 0, w - 1)
    f = (sx - x0)[..., None]
    rows = np.arange(h)[:, None]
    return img[rows, x0] * (1 - f) + img[rows, x1] * f


def depth_at(depth, sx):
    return sample_rows(depth[..., None], sx)[..., 0]


def inpaint_layer(rgb, depth, reach_px, short=256):
    """The inpaint pass at its own size and its mip chain, premultiplied."""
    h, w = depth.shape
    lw, lh = round32(short * w / h), short
    d = resize_map(depth, lw, lh)
    c = np.asarray(Image.fromarray(rgb.astype(np.uint8)).resize((lw, lh), Image.BILINEAR), np.float32)
    reach = reach_px * lw / w
    dmin = d.copy()
    dmax = d.copy()
    xs = np.arange(lw, dtype=np.float32)
    for i in range(1, 17):
        o = reach * i / 16.0
        for s in (-1, 1):
            v = depth_at(d, np.broadcast_to(xs + s * o, d.shape))
            dmin = np.minimum(dmin, v)
            dmax = np.maximum(dmax, v)
    span = dmax - dmin
    u = (d - dmin) / np.maximum(span, 1e-6)
    t = np.clip((u - 0.35) / 0.2, 0, 1)
    wgt = np.where(span > 0.06, 1 - t * t * (3 - 2 * t), 0.1).astype(np.float32)
    level = np.concatenate([c * wgt[..., None], wgt[..., None]], axis=2)
    levels = [level]
    while min(level.shape[:2]) > 1:
        hh, ww = level.shape[0] // 2 * 2, level.shape[1] // 2 * 2
        level = level[:hh, :ww].reshape(hh // 2, 2, ww // 2, 2, 4).mean(axis=(1, 3))
        levels.append(level)
    return levels


def pull(levels, sx, sy, w, h):
    """The finest level with weight enough at each point, as inpaintAt reads it."""
    out = np.zeros(sx.shape + (3,), np.float32)
    done = np.zeros(sx.shape, bool)
    for lv in levels:
        lh, lw = lv.shape[:2]
        px = np.clip((sx + 0.5) / w * lw - 0.5, 0, lw - 1)
        py = np.clip((sy + 0.5) / h * lh - 0.5, 0, lh - 1)
        x0 = np.floor(px).astype(int)
        y0 = np.floor(py).astype(int)
        x1 = np.clip(x0 + 1, 0, lw - 1)
        y1 = np.clip(y0 + 1, 0, lh - 1)
        fx = (px - x0)[..., None]
        fy = (py - y0)[..., None]
        s = (lv[y0, x0] * (1 - fx) + lv[y0, x1] * fx) * (1 - fy) \
            + (lv[y1, x0] * (1 - fx) + lv[y1, x1] * fx) * fy
        take = (~done) & (s[..., 3] > 0.2)
        out[take] = s[take][:, :3] / s[take][:, 3:4]
        done |= take
    return out


def warp(rgb, depth, disp, conv, fill, merge, levels=None):
    """One eye, as FRAGMENT_SRC draws it with the offset map in force."""
    h, w = depth.shape
    sx = gather(depth, disp, conv)
    out = sample_rows(rgb, sx)
    hstep = 1.0
    dm = depth_at(depth, sx - hstep)
    dp = depth_at(depth, sx + hstep)
    stretch = 1.0 + disp * (dp - dm) / (2.0 * hstep)
    if fill == "off":
        return out, stretch
    hole = stretch > 1.6
    hw = np.where(hole, np.clip((stretch - 1.6) / 1.4, 0, 1), 0.0)
    if merge:
        hw = hw * hw * (3 - 2 * hw)
    else:
        hw = np.where(stretch >= 2.2, 1.0, 0.0)
    direction = np.where(dp < dm, 1.0, -1.0)
    stepx = 4.0 * direction
    bx = sx.copy()
    bd = depth_at(depth, bx)
    active = hole.copy()
    for _ in range(12):
        nd = depth_at(depth, bx + stepx)
        go = active & (nd <= bd - 0.002)
        bx = np.where(go, bx + stepx, bx)
        bd = np.where(go, nd, bd)
        active = go
    bx = bx + stepx
    if fill == "inpaint":
        ys = np.broadcast_to(np.arange(h, dtype=np.float32)[:, None], sx.shape)
        col = pull(levels, sx, ys, w, h)
    else:
        fx = bx
        if merge:
            landed = bx + disp * (bd - conv)
            xs = np.arange(w, dtype=np.float32)[None, :]
            fx = bx + direction * np.abs(xs - landed)
        col = sample_rows(rgb, np.clip(fx, 0, w - 1))
    out = out * (1 - hw[..., None]) + col * hw[..., None]
    return out, stretch


def worst_box(stretch, bw, bh):
    """The window with the most stretched pixels, for the crops."""
    s = (stretch > 1.6).astype(np.float32)
    ii = s.cumsum(0).cumsum(1)
    h, w = s.shape
    best = (0, 0, 0)
    for y in range(0, h - bh, 16):
        for x in range(0, w - bw, 16):
            v = ii[y + bh - 1, x + bw - 1] - (ii[y - 1, x + bw - 1] if y else 0) \
                - (ii[y + bh - 1, x - 1] if x else 0) + (ii[y - 1, x - 1] if x and y else 0)
            if v > best[0]:
                best = (v, x, y)
    return best[1], best[2]


def main():
    zip_model = Zip()
    lines = []
    for name, aspect in PICTURES:
        rgb = np.asarray(Image.open(os.path.join(OUT, name + ".png")).convert("RGB"))
        H, W = rgb.shape[:2]
        ref = resize_map(np.load(os.path.join(OUT, name + "_da2l.npy")), W, H)
        lines.append("%s (%dx%d), reference Depth Anything V2 Large at iw3's 518 short side"
                     % (name, W, H))
        lines.append("  input                  pixels   corr     MAE/range  cpu ms")
        panels = [label(Image.fromarray(rgb), name), label(gray(ref), "DA2-L 518 (iw3)")]
        for short in (288, 384):
            sw, sh = round32(short * 16 / 9), short
            variants = [("stretched %dx%d" % (sw, sh), sw, sh)]
            ow, oh = own_shape(short, aspect)
            pw, ph = same_pixels(sw * sh, aspect)
            if (ow, oh) != (sw, sh):
                variants.append(("own shape %dx%d (same short)" % (ow, oh), ow, oh))
            if (pw, ph) not in ((sw, sh), (ow, oh)):
                variants.append(("own shape %dx%d (same pixels)" % (pw, ph), pw, ph))
            for label_text, w, h in variants:
                d, ms = zip_model(rgb, w, h)
                c, mae = score(resize_map(d, W, H), ref)
                lines.append("  %-30s %7d  %.4f   %.4f     %.0f" % (label_text, w * h, c, mae, ms))
                if short == 384:
                    panels.append(label(gray(resize_map(d, W, H)), label_text))
        row_of(panels, 360).save(os.path.join(OUT, "aspect_%s.png" % name))

        # B. The warp on the own shape map at 384, one eye, at the 3D tab's
        # top separation (1.5 % of the width) so the gaps are easy to see
        ow, oh = own_shape(384, aspect)
        d, _ = zip_model(rgb, ow, oh)
        base = norm01(d)
        disp = 0.015 * W
        conv = 0.5
        rgbf = rgb.astype(np.float32)
        results = {}
        timings = {}
        for dil in (0, 2):
            dd = dilate(base.copy(), dil) if dil else base
            full = resize_map(dd, W, H)
            reach = abs(disp) * max(conv, 1 - conv) + 2
            levels = inpaint_layer(rgbf, full, reach)
            for fill, merge in (("off", False), ("fill", False), ("fill", True), ("inpaint", True)):
                start = time.time()
                out, stretch = warp(rgbf, full, disp, conv, fill, merge, levels)
                timings[(dil, fill, merge)] = (time.time() - start) * 1000
                results[(dil, fill, merge)] = (out, stretch)
        x, y = worst_box(results[(0, "off", False)][1], 360, 240)
        crops = []
        for key, text in (((0, "off", False), "plain warp"), ((2, "off", False), "dilation 2"),
                          ((2, "fill", False), "dil 2 + Fill"), ((2, "fill", True), "dil 2 + Fill merged"),
                          ((2, "inpaint", True), "dil 2 + Inpaint merged"), ((0, "fill", True), "Fill merged, no dil")):
            out, stretch = results[key]
            crop = np.clip(out[y:y + 240, x:x + 360], 0, 255).astype(np.uint8)
            crops.append(label(Image.fromarray(crop), text))
            hole = float((stretch > 1.6).mean() * 100)
            lines.append("  warp %-26s stretched >1.6: %.2f %% of pixels" % (text, hole))
        src = label(Image.fromarray(rgb[y:y + 240, x:x + 360]), "source")
        top = row_of([src] + crops[:3], 240)
        bottom = row_of(crops[3:] + [label(gray(resize_map(dilate(base.copy(), 2), W, H)[y:y + 240, x:x + 360]),
                                           "depth, dil 2")], 240)
        sheet = Image.new("RGB", (max(top.width, bottom.width), 484), (40, 40, 40))
        sheet.paste(top, (0, 0))
        sheet.paste(bottom, (0, 244))
        sheet.save(os.path.join(OUT, "warp_%s.png" % name))
        lines.append("  dilation x2 on the %dx%d map in numpy: %.1f ms" % (
            ow, oh, timeit(lambda: dilate(base.copy(), 2))))
        lines.append("")
    text = "\n".join(lines)
    print(text)
    with open(os.path.join(OUT, "round3_lab.txt"), "w") as f:
        f.write(text + "\n")


def timeit(fn):
    start = time.time()
    fn()
    return (time.time() - start) * 1000


if __name__ == "__main__":
    main()
