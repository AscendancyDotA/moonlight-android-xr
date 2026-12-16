"""Params + GFLOPs (torch FlopCounterMode, MAC*2) of ZipDepth and the metric models at Quest-like inputs, GPU ms here."""
import os
import sys
import time

sys.path.insert(0, ".")
import torch  # noqa: E402
from torch.utils.flop_counter import FlopCounterMode  # noqa: E402

R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "ZipDepth")
sys.path.insert(0, os.path.join(R, "scripts"))
sys.modules["onnxsim"] = None


def stats(name, model, shape):
    model = model.eval()
    x = torch.rand(*shape)
    with torch.inference_mode():
        with FlopCounterMode(display=False) as fc:
            model(x)
    p = sum(t.numel() for t in model.parameters())
    model = model.cuda()
    xc = x.cuda()
    with torch.inference_mode(), torch.autocast("cuda", dtype=torch.float16):
        for _ in range(3):
            model(xc)
        torch.cuda.synchronize()
        t = time.time()
        for _ in range(10):
            model(xc)
        torch.cuda.synchronize()
    ms = (time.time() - t) * 100
    print(f"{name:28s} in {tuple(shape[-2:])}  params {p / 1e6:7.1f} M  GFLOPs {fc.get_total_flops() / 1e9:8.1f}"
          f"  3090 fp16 {ms:6.1f} ms", flush=True)
    model.cpu()
    del model
    torch.cuda.empty_cache()


import export  # noqa: E402

z = export.load_model(os.path.join(R, "checkpoints", "zipdepth_base.pth"), "base", "balanced", "cpu",
                      upsample_unfold=False)
stats("ZipDepth", z, (1, 3, 384, 512))
stats("ZipDepth", z, (1, 3, 512, 672))

import iw3.models  # noqa: E402,F401
from iw3.depth_model_factory import create_depth_model  # noqa: E402

for tag in ("N_S", "N_L"):
    m = create_depth_model(f"Any_V2_{tag}")
    m.load(gpu=0, resolution=518)
    net = m.model.cpu().float()
    stats(f"DA2-Metric-{tag[-1]}", net, (1, 3, 378, 504))
    stats(f"DA2-Metric-{tag[-1]}", net, (1, 3, 518, 686))
    del m, net

hub = os.path.abspath("iw3/pretrained_models/hub/nagadomi_Depth-Anything-3_iw3_main/src")
sys.path.insert(0, hub)
from depth_anything_3.cfg import create_object, load_config  # noqa: E402
from depth_anything_3.registry import MODEL_REGISTRY  # noqa: E402


class D3(torch.nn.Module):
    def __init__(self):
        super().__init__()
        self.m = create_object(load_config(MODEL_REGISTRY["da3metric-large"]))

    def forward(self, x):
        return self.m(x.unsqueeze(1))["depth"]


stats("DA3-Metric-L", D3(), (1, 3, 378, 504))
stats("DA3-Metric-L", D3(), (1, 3, 504, 672))
