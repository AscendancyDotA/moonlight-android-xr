"""C networks (parity.c) against the trained nets on 40 NYU/KITTI pictures. iw3 venv:
  parity.py <metric root> <dll> <head net.pt> <interim net.pt> <parity.exe> <tmp.bin>"""
import os
import subprocess
import sys

import numpy as np

root, dllp, hp, qp, exe, tmp = sys.argv[1:7]
HERE = os.path.dirname(os.path.abspath(__file__))
sys.argv = [sys.argv[0], root, dllp, tmp, "--summary"]
exec(open(os.path.join(HERE, "eval12.py")).read().split("def main():")[0])
h, q = NpNet(hp), NpNet(qp)  # noqa: F821
rows, ref = [], []
for s in ("nyu", "kitti"):
    d = os.path.join(root, "pred", "zip384", s)
    for f in sorted(x for x in os.listdir(d) if x.endswith("_s.npy"))[:20]:
        raw = np.load(os.path.join(d, f.replace("_s.npy", ".npy")))
        emb = np.load(os.path.join(d, f))
        ft, lo, hi = feats(raw)  # noqa: F821
        ls = np.log(max(hi - lo, 1e-9))
        rows.append(np.concatenate([ft, [ls], emb]).astype(np.float32))
        ref.append(h(ft, ls, emb) + q(ft, ls, None))
np.stack(rows).tofile(tmp)
out = np.array([[float(v) for v in line.split()] for line in subprocess.run([exe, tmp], capture_output=True,
                                                                                text=True).stdout.splitlines()])
print("pictures", len(ref), "max |C - torch| (log shift, log near, histogram log shift, log near):",
      np.abs(out - np.array(ref)).max(0))
