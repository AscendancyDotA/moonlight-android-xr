"""Desktop CPU (XNNPACK, 4 threads) time of the shipped ZipDepth export before and after round 12's summary output,
interleaved runs at the app's sizes. WSL: ~/mlxr/conv/bin/python exportcost.py <old.tflite> <new.tflite>"""
import sys
import time

import numpy as np
import tensorflow as tf

old, new = sys.argv[1], sys.argv[2]
res = {}
for w, h in ((512, 288), (672, 384), (896, 512)):
    its = {}
    for name, p in (("old", old), ("new", new)):
        it = tf.lite.Interpreter(model_path=p, num_threads=4)
        it.resize_tensor_input(it.get_input_details()[0]["index"], [1, h, w, 3])
        it.allocate_tensors()
        it.set_tensor(it.get_input_details()[0]["index"], np.random.rand(1, h, w, 3).astype(np.float32))
        it.invoke()
        its[name] = it
    ts = {"old": [], "new": []}
    for k in range(12):
        for name in ("old", "new") if k % 2 == 0 else ("new", "old"):
            t = time.perf_counter()
            its[name].invoke()
            ts[name].append(1000 * (time.perf_counter() - t))
    print("%dx%d: old %.1f ms, new %.1f ms (median of 12, interleaved)" % (
        w, h, np.median(ts["old"]), np.median(ts["new"])), flush=True)
