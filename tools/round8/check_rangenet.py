#!/usr/bin/env python3
#
# Round 8: the shipped header (through the lab library) against the torch
# network it was written from, on the validation pictures' features.
#   /e/dev/iw3py.sh tools/round8/check_rangenet.py <train-dir> <lib.dll>
import ctypes
import os
import sys

import numpy as np
import torch

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from train_rangenet import Net  # noqa: E402


def main():
    d, libp = sys.argv[1], sys.argv[2]
    ck = torch.load(os.path.join(d, "rangenet.pt"), weights_only=False)
    mean, std = ck["mean"], ck["std"]
    net = Net(len(mean))
    net.load_state_dict(ck["net"])
    recs = list(np.load(os.path.join(d, "samples.npz"), allow_pickle=True)["recs"])[:300]
    lib = ctypes.CDLL(libp)
    f = ctypes.POINTER(ctypes.c_float)
    lib.labNet.argtypes = [f, ctypes.c_float, f]
    worst = 0.0
    for r in recs:
        feat = np.ascontiguousarray(r["feat"], np.float32)
        ls = float(np.log(r["span"]))
        out = np.zeros(2, np.float32)
        lib.labNet(feat.ctypes.data_as(f), ls, out.ctypes.data_as(f))
        x = np.concatenate([feat, [ls]])[: len(mean)]
        with torch.no_grad():
            t = net(torch.tensor(((x - mean) / std)[None], dtype=torch.float32))[0].numpy()
        t = np.clip(t, [-6.9, -2.3], [6.9, 6.2])
        worst = max(worst, float(np.abs(t - out).max()))
    print("C header vs torch, %d pictures: worst difference %.2e (log units)" % (len(recs), worst))


if __name__ == "__main__":
    main()
