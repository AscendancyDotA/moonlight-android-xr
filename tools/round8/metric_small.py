#!/usr/bin/env python3
#
# Round 8: the on-device metric candidate, Depth Anything V2 Metric Small
# (Apache-2.0, 24.8 M params, Hypersim indoor / Virtual KITTI outdoor):
# desktop CPU time at a small fixed input and an ONNX export for onnx2tf.
#   /e/dev/iw3py.sh tools/round8/metric_small.py <out-dir> [--h 266 --w 476]
import os
import sys
import time

sys.path.insert(0, ".")

import torch  # noqa: E402


def main():
    out = sys.argv[1]
    h = int(sys.argv[sys.argv.index("--h") + 1]) if "--h" in sys.argv else 266
    w = int(sys.argv[sys.argv.index("--w") + 1]) if "--w" in sys.argv else 476
    os.makedirs(out, exist_ok=True)
    import iw3.models  # noqa: F401
    from iw3.depth_model_factory import create_depth_model
    torch.set_num_threads(4)
    for tag in ("N", "K"):
        m = create_depth_model(f"Any_V2_{tag}_S")
        m.load(gpu=-1, resolution=518)
        net = m.model.float().eval()
        # erf has no LiteRT builtin (onnx2tf leaves it as a Flex op): the
        # tanh form of GELU instead, within 1e-3 of it
        for mod in net.modules():
            if isinstance(mod, torch.nn.GELU):
                mod.approximate = "tanh"
        x = torch.rand(1, 3, h, w)
        with torch.inference_mode():
            for _ in range(2):
                net(x)
            t = time.perf_counter()
            for _ in range(5):
                y = net(x)
            ms = (time.perf_counter() - t) / 5 * 1000
        print(f"DA2 metric small {tag}: {w}x{h} torch CPU 4 threads {ms:.0f} ms, out {tuple(y.shape)}",
              flush=True)
        path = os.path.join(out, f"da2_metric_{tag}_s_{w}x{h}.onnx")
        torch.onnx.export(net, x, path, opset_version=17, input_names=["image"], output_names=["depth"],
                          dynamo=False)
        print("wrote", path, os.path.getsize(path) // 1024, "KB", flush=True)


if __name__ == "__main__":
    main()
