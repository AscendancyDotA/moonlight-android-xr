import sys

import numpy as np
from PIL import Image

d = sys.argv[1]
name = sys.argv[2]
ims = {k: np.asarray(Image.open(f"{d}/blur_{name}_{k}_full.png"), np.float64)
       for k in ("screen", "round6", "round7")}
lit = ims["screen"].sum(2) > 0
ys, xs = np.nonzero(lit)
sl = (slice(ys.min() + 4, ys.max() - 4), slice(xs.min() + 4, xs.max() - 4))


def grad(a):
    g = a.mean(2)
    return np.abs(np.diff(g, axis=1)).mean() + np.abs(np.diff(g, axis=0)).mean()


ref = ims["screen"][sl]
for k in ("screen", "round6", "round7"):
    a = ims[k][sl]
    mse = ((a - ref) ** 2).mean()
    psnr = 99.0 if mse == 0 else 10 * np.log10(255 ** 2 / mse)
    print(f"{k:7s} edge energy {grad(a):6.2f} (screen {grad(ref):.2f}), PSNR vs flat screen {psnr:5.1f} dB")
