#!/usr/bin/env python3
#
# Round 8: the flat content detector's two shares (uniform texels, hard edge
# texels; xr_depthrange.c rangeFlatScore, restated in numpy) over the guides
# of the desktops and of everything else, and the false/true positive rate of
# candidate thresholds.
#   /e/dev/iw3py.sh tools/round8/flat_stats.py <zip-dir> [n-others]
import os
import random
import sys

import numpy as np


def shares(g, udiff=3, dark=24, ediff=120):
    c = g[:-1, :-1, :3].astype(np.int32)
    rt = g[:-1, 1:, :3].astype(np.int32)
    dn = g[1:, :-1, :3].astype(np.int32)
    d = np.abs(c - rt).sum(2) + np.abs(c - dn).sum(2)
    luma = (77 * c[..., 0] + 150 * c[..., 1] + 29 * c[..., 2]) >> 8
    u = ((d <= udiff) & (luma >= dark)).mean()
    e = ((d >= ediff) & ~((d <= udiff) & (luma >= dark))).mean()
    return u, e


def ss(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def main():
    zdir = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
    names = sorted(f[:-10] for f in os.listdir(zdir) if f.endswith("_guide.npy"))
    desk = [x for x in names if x.startswith("desk_")]
    other = [x for x in names if not x.startswith("desk_")]
    random.seed(8)
    other = random.sample(other, min(n, len(other)))
    D = np.array([shares(np.load(os.path.join(zdir, x + "_guide.npy"))) for x in desk])
    O = np.array([shares(np.load(os.path.join(zdir, x + "_guide.npy"))) for x in other])
    for label, a in (("desk", D), ("other", O)):
        print(label, "uniform p10/50/90 %.3f %.3f %.3f" % tuple(np.percentile(a[:, 0], [10, 50, 90])),
              "edges p10/50/90 %.4f %.4f %.4f" % tuple(np.percentile(a[:, 1], [10, 50, 90])))
    best = None
    for u0 in (0.10, 0.15, 0.2, 0.25, 0.3):
        for du in (0.15, 0.25, 0.3):
            for e0 in (0.002, 0.004, 0.006):
                for de in (0.006, 0.01, 0.016):
                    sd = ss(u0, u0 + du, D[:, 0]) * ss(e0, e0 + de, D[:, 1])
                    so = ss(u0, u0 + du, O[:, 0]) * ss(e0, e0 + de, O[:, 1])
                    tp, fp = (sd > 0.5).mean(), (so > 0.5).mean()
                    score = tp - 4 * fp
                    if best is None or score > best[0]:
                        best = (score, u0, u0 + du, e0, e0 + de, tp, fp, sd.mean(), so.mean())
    print("best U0 %.2f U1 %.2f E0 %.3f E1 %.3f: desktops over 0.5 %.1f%%, others %.1f%%, mean %.2f / %.3f"
          % (best[1], best[2], best[3], best[4], best[5] * 100, best[6] * 100, best[7], best[8]))
    sd = ss(0.30, 0.60, D[:, 0]) * ss(0.004, 0.02, D[:, 1])
    so = ss(0.30, 0.60, O[:, 0]) * ss(0.004, 0.02, O[:, 1])
    print("current: desktops over 0.5 %.1f%%, others %.1f%%" % ((sd > 0.5).mean() * 100, (so > 0.5).mean() * 100))


if __name__ == "__main__":
    main()
