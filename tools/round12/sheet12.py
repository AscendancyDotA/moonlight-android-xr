"""Round 12 sheet: picture | GT | R11 (ZipDepth 384 + round 11 learned range) | R12 (picture aware head) |
DA3-Metric-L, one metre scale per row (tools/metric/sheet.py with the new network).
  /e/dev/iw3py.sh sheet12.py <root> <dll> <eval12 out> <head net.pt> <out.png>
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont

root, dllp, evout, netp, outp = sys.argv[1:6]
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0], root, dllp, evout, "--summary"]
exec(open(os.path.join(HERE, "eval12.py")).read().split("def main():")[0])
NET = NpNet(netp)  # noqa: F821
sys_netkey = os.environ.get("NETKEY", "h65_384")
H = 170
font = ImageFont.truetype("C:/Windows/Fonts/segoeui.ttf", 19)
small = ImageFont.truetype("C:/Windows/Fonts/segoeui.ttf", 14)
bold = ImageFont.truetype("C:/Windows/Fonts/segoeuib.ttf", 15)


def turbo(x):
    x = x[..., None]
    v = np.concatenate([np.ones_like(x), x, x**2, x**3, x**4, x**5], -1)
    r = v @ np.array([0.13572138, 4.61539260, -42.66032258, 132.13108234, -152.94239396, 59.28637943])
    g = v @ np.array([0.09140261, 2.19418839, 4.84296658, -14.18503333, 4.27729857, 2.82956604])
    b = v @ np.array([0.10667330, 12.64194608, -60.58204836, 110.36276771, -89.90310912, 27.34824973])
    return np.clip(np.stack([r, g, b], -1), 0, 1)


def colour(z, vmax, mask=None):
    # near = red, far = blue, linear metres 0..vmax
    n = 1 - np.clip(z / vmax, 0, 1)
    rgb = (turbo(n) * 255).astype(np.uint8)
    if mask is not None:
        rgb[~mask] = 40
    return rgb


def pick(s, kind, qs):
    recs = [json.loads(line) for line in open(os.path.join(evout, s + ".jsonl"))]
    if kind:
        recs = [r for r in recs if r["kind"] == kind]
    recs.sort(key=lambda r: r["r11_384"]["absrel"])
    return [recs[int(q * (len(recs) - 1))] for q in qs]


rows = []
for s, kind, label in (("nyu", None, "NYUv2"), ("diode", "indoor", "DIODE innen"), ("diode", "outdoor", "DIODE aussen"),
                       ("kitti", None, "KITTI"), ("sintel", None, "Sintel CGI")):
    for r in pick(s, kind, (0.3, 0.7)):
        rows.append((s, label, r))

tiles = []
for s, label, r in rows:
    id_ = r["id"]
    sd = os.path.join(root, "sets", s)
    meta = json.load(open(os.path.join(sd, "meta.json")))[id_]
    im = Image.open(os.path.join(sd, "img", id_ + ".png")).convert("RGB")
    g = np.load(os.path.join(sd, "gt", id_ + ".npy")).astype(np.float32)
    valid = (g > 1e-3) & (g <= meta["cap"])
    if s == "kitti":  # sparse lidar: thicken the points for the eye
        from scipy.ndimage import grey_dilation
        g = grey_dilation(np.where(valid, -g, -1e9), size=(5, 5)) * -1
        valid = g < 1e8
    raw = np.load(os.path.join(root, "pred", "zip384", s, id_ + ".npy"))
    ours, _ = ours_metres(raw, g.shape)  # noqa: F821
    f_, lo_, hi_ = feats(raw)  # noqa: F821
    a_, b_ = NET(f_, np.log(max(hi_ - lo_, 1e-9)), np.load(os.path.join(root, "pred", "zip384", s, id_ + "_s.npy")))
    r12 = metres(raw, g.shape, lo_, hi_, float(np.exp(a_)), float(np.exp(b_)))  # noqa: F821
    info3 = json.load(open(os.path.join(root, "pred", "da3m", s, "_info.json")))
    da3 = up(np.load(os.path.join(root, "pred", "da3m", s, id_ + ".npy")), g.shape) * (
        meta["f"] * info3[id_][0] / g.shape[1]) / 300.0
    vmax = float(np.percentile(g[valid], 98)) * 1.1
    w = int(round(H * im.width / im.height))
    w = min(w, int(H * 2.4))
    imgs = [im.resize((w, H), Image.LANCZOS), Image.fromarray(colour(g, vmax, valid)).resize((w, H), Image.NEAREST)]
    notes = [f"{label}", f"GT  nächstes {r['r11_384']['near_gt']:.1f} m  Median {r['r11_384']['med_gt']:.1f} m"]
    for key, z in (("r11_384", ours), ("NETKEY", r12), ("da3m", da3)):
        imgs.append(Image.fromarray(colour(z, vmax)).resize((w, H), Image.BILINEAR))
        m = r[key if key != "NETKEY" else sys_netkey]
        notes.append(f"AbsRel {m['absrel']:.2f}  nächstes {m['near_p']:.1f} m  Median {m['med_p']:.1f} m")
    tiles.append((imgs, notes, w, vmax))

W = max(t[2] for t in tiles)
gap, top, cb = 6, 40, 46
cols = ["Bild", "Ground Truth (Messung)", "Vorher: Gelernt (R11)", "Nachher: Gelernt (R12)",
        "DA3-Metric-L (echte Brennweite)"]
rowh = H + 22 + cb
sheet = Image.new("RGB", (5 * (W + gap) + gap, top + len(tiles) * rowh + 10), "white")
dr = ImageDraw.Draw(sheet)
for c, t in enumerate(cols):
    dr.text((gap + c * (W + gap) + 4, 8), t, fill="black", font=font)
for i, (imgs, notes, w, vmax) in enumerate(tiles):
    y = top + i * rowh
    for c, im in enumerate(imgs):
        x = gap + c * (W + gap)
        sheet.paste(im, (x, y))
        dr.text((x + 2, y + H + 2), notes[c], fill="black", font=bold if c == 0 else small)
    # metre colour bar for this row under the GT..DA3 columns
    bx, by, bw = gap + (W + gap), y + H + 24, 4 * (W + gap) - gap
    bar = (turbo(1 - np.linspace(0, 1, bw))[None].repeat(12, 0) * 255).astype(np.uint8)
    sheet.paste(Image.fromarray(bar), (bx, by))
    step = [0.5, 1, 2, 5, 10, 20, 50][int(np.searchsorted([2.5, 5, 10, 25, 50, 100], vmax))]
    t = 0.0
    while t <= vmax:
        xx = bx + int(t / vmax * (bw - 1))
        dr.line([(xx, by + 12), (xx, by + 16)], fill="black")
        dr.text((xx - 6, by + 15), f"{t:g} m", fill="black", font=small)
        t += step
sheet.save(outp)
print(outp, sheet.size)
