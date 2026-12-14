import sys
import time

import numpy as np
import onnxruntime as ort
import tensorflow as tf

folded, tfl = sys.argv[1], sys.argv[2]
sess = ort.InferenceSession(folded, providers=["CPUExecutionProvider"])
inp = sess.get_inputs()[0]
x = np.random.default_rng(8).normal(0, 1, inp.shape).astype(np.float32)
ref = sess.run(None, {inp.name: x})[0].ravel()
for threads in (4,):
    it = tf.lite.Interpreter(model_path=tfl, num_threads=threads)
    it.allocate_tensors()
    d = it.get_input_details()[0]
    print("input", d["shape"], "output", it.get_output_details()[0]["shape"])
    xin = np.transpose(x, (0, 2, 3, 1)) if list(d["shape"]) != list(inp.shape) else x
    it.set_tensor(d["index"], xin)
    it.invoke()
    got = it.get_tensor(it.get_output_details()[0]["index"]).ravel()
    print("tflite vs onnxruntime: corr %.6f, max abs %.4f m, ref range %.2f..%.2f" % (
        np.corrcoef(ref, got)[0, 1], np.abs(ref - got).max(), ref.min(), ref.max()))
    for _ in range(2):
        it.invoke()
    t = time.perf_counter()
    for _ in range(5):
        it.invoke()
    print("LiteRT CPU %d threads: %.0f ms" % (threads, (time.perf_counter() - t) / 5 * 1000))
t = time.perf_counter()
for _ in range(5):
    sess.run(None, {inp.name: x})
print("onnxruntime CPU: %.0f ms" % ((time.perf_counter() - t) / 5 * 1000))
