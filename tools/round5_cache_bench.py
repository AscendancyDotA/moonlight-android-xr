"""Desktop timing for the round 5 model cache: what building ZipDepth (and the
inpaint net) at a new input size costs on LiteRT's CPU path (XNNPACK, the
headset's fallback), against finding an already built interpreter again.
The GPU delegate's compile is only measurable on the headset (log lines
"compiled in N ms ... kernels compiled and saved / kernels from disk")."""
import sys, time
import numpy as np
from ai_edge_litert.interpreter import Interpreter

ASSETS = sys.argv[1]
SIZES = [(672, 384), (928, 384), (512, 384), (672, 384), (512, 288)]


def build(path, w, h, c):
    t = time.perf_counter()
    it = Interpreter(model_path=path, num_threads=2)
    inp = it.get_input_details()[0]
    it.resize_tensor_input(inp["index"], [1, h, w, c])
    it.allocate_tensors()
    it.set_tensor(inp["index"], np.zeros((1, h, w, c), np.float32))
    it.invoke()
    return it, (time.perf_counter() - t) * 1000


def bench(name, path, c, sizes):
    cache = {}
    for (w, h) in sizes:
        t = time.perf_counter()
        hit = (w, h) in cache
        if hit:
            it = cache[(w, h)]
            ms = (time.perf_counter() - t) * 1000
        else:
            it, ms = build(path, w, h, c)
            cache[(w, h)] = it
        inp = it.get_input_details()[0]
        t = time.perf_counter()
        it.set_tensor(inp["index"], np.random.rand(1, h, w, c).astype(np.float32))
        it.invoke()
        run = (time.perf_counter() - t) * 1000
        print(f"{name} {w}x{h}: {'cache hit' if hit else 'build'} {ms:.3f} ms, then a run {run:.0f} ms")


bench("ZipDepth", ASSETS + "/zipdepth_resizable_fp16.tflite", 3, SIZES)
bench("Inpaint net", ASSETS + "/light_inpaint_v1_fp16.tflite", 4,
      [(704, 320), (704, 320)])
