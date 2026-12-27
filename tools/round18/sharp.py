"""How much of the test chart (ChartXR, debug builds) arrives on the headset's display.
sharp.py <screenshot> [stream width] [stream height]: finds the four red squares in the left eye, and for the patches of lines 1 to 4 stream
pixels wide says which share of their contrast is left (1 = all) and how strong what does not belong there is (false patterns)."""
import sys
import numpy as np
from PIL import Image

def markers(a):
    r = (a[..., 0] > 150) & (a[..., 1] < 90) & (a[..., 2] < 90)
    ys, xs = np.nonzero(r)
    if len(xs) < 40: raise SystemExit("no markers")
    mx, my = (xs.min() + xs.max()) / 2, (ys.min() + ys.max()) / 2
    out = []
    for sx, sy in ((-1, -1), (1, -1), (-1, 1), (1, 1)):
        m = ((xs - mx) * sx > 0) & ((ys - my) * sy > 0)
        out.append((xs[m].mean(), ys[m].mean()))
    return np.array(out)

def homography(src, dst):
    rows = []
    for (x, y), (u, v) in zip(src, dst):
        rows += [[x, y, 1, 0, 0, 0, -u * x, -u * y, -u], [0, 0, 0, x, y, 1, -v * x, -v * y, -v]]
    return np.linalg.svd(np.array(rows, float))[2][-1].reshape(3, 3)

def measure(path, eye=0):
    im = Image.open(path).convert("RGB")
    a = np.asarray(im, float)[:, im.width // 2 * eye : im.width // 2 * (eye + 1)]
    pts = markers(a)
    h = homography(pts, [(-400, -300), (400, -300), (-400, 300), (400, 300)])
    yy, xx = np.mgrid[int(pts[:, 1].min()) : int(pts[:, 1].max()), int(pts[:, 0].min()) : int(pts[:, 0].max())]
    w = h[2, 0] * xx + h[2, 1] * yy + h[2, 2]
    u, v = (h[0, 0] * xx + h[0, 1] * yy + h[0, 2]) / w, (h[1, 0] * xx + h[1, 1] * yy + h[1, 2]) / w
    g = a[int(pts[:, 1].min()) : int(pts[:, 1].max()), int(pts[:, 0].min()) : int(pts[:, 0].max()), 1]
    out = {"px": round(float(np.hypot(*(pts[1] - pts[0]))) / 800, 3)}
    for name, top, along in (("|", -280, 0), ("=", -100, 1)):
        for i in range(4):
            n, x0 = i + 1, -370 + i * 190
            amp, rest = [], []
            # small tiles: the lens correction bends the picture, a tile is straight enough
            for ty in range(4):
                for tx in range(4):
                    m = (u > x0 + 8 + tx * 38) & (u < x0 + 46 + tx * 38) & (v > top + 8 + ty * 36) & (v < top + 44 + ty * 36)
                    if m.sum() < 60: continue
                    c = (v if along else u)[m]
                    best = None
                    for f in np.linspace(0.97, 1.03, 13):
                        p = np.pi * c * f / n
                        M = np.stack([np.ones_like(p), np.cos(p), np.sin(p)], 1)
                        k, *_ = np.linalg.lstsq(M, g[m], rcond=None)
                        r = np.std(g[m] - M @ k)
                        if best is None or r < best[0]: best = (r, np.hypot(k[1], k[2]))
                    amp.append(best[1]); rest.append(best[0])
            # (black and white lines have 4/pi times their half height in the first wave)
            out[f"{n}{name}"] = round(float(np.mean(amp)) / (127.5 * 4 / np.pi), 2) if amp else None
            out[f"{n}{name}~"] = round(float(np.mean(rest)) / 127.5, 2) if rest else None
    return out, pts

if __name__ == "__main__":
    print(measure(sys.argv[1])[0])
