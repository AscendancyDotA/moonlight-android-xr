#!/usr/bin/env python3
#
# Round 8: Depth Anything V2 Metric Small (Apache-2.0) ONNX (from
# tools/round8/metric_small.py) to LiteRT fp16 with the same onnx2tf route as
# ZipDepth, then checked against onnxruntime and timed on the CPU (XNNPACK,
# 4 threads), and its ops listed against the GPU delegate's analyzer.
#   ~/mlxr/conv/bin/python tools/round8/convert_metric_small.py <model.onnx> <out-dir>
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from convert_common import fold, run_onnx2tf  # noqa: E402


def main():
    onnx_file, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    stem = os.path.splitext(os.path.basename(onnx_file))[0]
    folded = os.path.join(out, stem + ".onnx")
    t = time.time()
    fold(onnx_file, folded)
    tfl = run_onnx2tf(folded, os.path.join(out, "tf_" + stem))
    print("converted in %.0f s: %s (%d KB)" % (time.time() - t, tfl, os.path.getsize(tfl) // 1024))

    import onnxruntime as ort
    import tensorflow as tf
    sess = ort.InferenceSession(folded, providers=["CPUExecutionProvider"])
    inp = sess.get_inputs()[0]
    shape = inp.shape
    x = np.random.default_rng(8).normal(0, 1, shape).astype(np.float32)
    ref = sess.run(None, {inp.name: x})[0].ravel()
    it = tf.lite.Interpreter(model_path=tfl, num_threads=4)
    it.allocate_tensors()
    d = it.get_input_details()[0]
    xin = np.transpose(x, (0, 2, 3, 1)) if list(d["shape"]) != list(shape) else x
    it.set_tensor(d["index"], xin)
    it.invoke()
    got = it.get_tensor(it.get_output_details()[0]["index"]).ravel()
    print("tflite vs onnxruntime: corr %.6f, max abs %.4f m" % (np.corrcoef(ref, got)[0, 1],
                                                                np.abs(ref - got).max()))
    for _ in range(2):
        it.invoke()
    t = time.perf_counter()
    for _ in range(5):
        it.invoke()
    print("LiteRT CPU 4 threads: %.0f ms" % ((time.perf_counter() - t) / 5 * 1000))
    try:
        tf.lite.experimental.Analyzer.analyze(model_path=tfl, gpu_compatibility=True)
    except Exception as e:  # noqa: BLE001
        print("analyzer failed:", e)


if __name__ == "__main__":
    main()
