"""Metric teachers on the GT sets (iw3 venv, GPU). Saves float16 maps at the model's own output size:
  <root>/pred/<model>/<set>/<id>.npy    metres for da2_*; raw net output for da3m (x focal_proc/300 later)
  <root>/pred/<model>/<set>/_info.json  {id: [proc_w, proc_h]} and ms per map
  cd /e/dev/nunif-lab && /e/dev/iw3py.sh <abs>/teach.py <root> <set,set> <model,model>
models: da2_NL da2_KL da2_NS da2_KS da3m
"""
import json
import os
import sys
import time

sys.path.insert(0, ".")
import numpy as np  # noqa: E402
import torch  # noqa: E402
import torch.nn.functional as F  # noqa: E402
from PIL import Image  # noqa: E402

root = sys.argv[1]
sets = sys.argv[2].split(",")
models = sys.argv[3].split(",")


def load_da3m():
    hub = os.path.abspath("iw3/pretrained_models/hub/nagadomi_Depth-Anything-3_iw3_main/src")
    sys.path.insert(0, hub)
    import safetensors.torch
    from depth_anything_3.cfg import create_object, load_config
    from depth_anything_3.registry import MODEL_REGISTRY
    model = create_object(load_config(MODEL_REGISTRY["da3metric-large"]))
    sd = safetensors.torch.load_file("iw3/pretrained_models/hub/checkpoints/da3metric-large.safetensors")
    sd = {k[len("model."):]: v for k, v in sd.items() if k.startswith("model.")}
    _, unexpected = model.load_state_dict(sd, strict=False)
    assert not unexpected, unexpected
    return model.eval().cuda()


MEAN = torch.tensor([0.485, 0.456, 0.406]).reshape(1, 3, 1, 1).cuda()
STD = torch.tensor([0.229, 0.224, 0.225]).reshape(1, 3, 1, 1).cuda()


def da3_infer(model, im, res=504):
    x = torch.from_numpy(np.asarray(im)).permute(2, 0, 1)[None].float().cuda() / 255.0
    H, W = x.shape[-2:]
    if H <= W:
        nh, nw = res, int(W * res / H)
        nw -= nw % 14
    else:
        nw, nh = res, int(H * res / W)
        nh -= nh % 14
    x = F.interpolate(x, size=(nh, nw), mode="bilinear", align_corners=False, antialias=True)
    x = ((x - MEAN) / STD).unsqueeze(1)
    with torch.inference_mode(), torch.autocast(device_type="cuda", dtype=torch.float16):
        z = model(x)
    return z["depth"].reshape(nh, nw).float(), (nw, nh)


import iw3.models  # noqa: E402,F401
from iw3.depth_model_factory import create_depth_model  # noqa: E402

for mname in models:
    if mname == "da3m":
        model = load_da3m()
    else:
        tag = mname.split("_")[1]  # NL, KS...
        model = create_depth_model(f"Any_V2_{tag[0]}_{tag[1]}")
        model.load(gpu=0, resolution=518)
        model.disable_ema()
    for s in sets:
        sd = os.path.join(root, "sets", s)
        od = os.path.join(root, "pred", mname, s)
        os.makedirs(od, exist_ok=True)
        meta = json.load(open(os.path.join(sd, "meta.json")))
        info, ts = {}, []
        for k, id_ in enumerate(sorted(meta)):
            im = Image.open(os.path.join(sd, "img", id_ + ".png")).convert("RGB")
            torch.cuda.synchronize()
            t = time.time()
            if mname == "da3m":
                d, proc = da3_infer(model, im)
            else:
                with torch.inference_mode():
                    d = -model.infer(im, tta=False, enable_amp=True, edge_dilation=0, depth_aa=False).float()
                d = d.squeeze()
                proc = (d.shape[1], d.shape[0])
            torch.cuda.synchronize()
            ts.append(time.time() - t)
            info[id_] = list(proc)
            np.save(os.path.join(od, id_ + ".npy"), d.cpu().numpy().astype(np.float16))
            if k % 200 == 0:
                print(mname, s, k, len(meta), proc, float(d.median()), flush=True)
        info["_ms"] = 1000 * float(np.median(ts[3:]))
        json.dump(info, open(os.path.join(od, "_info.json"), "w"))
        print(mname, s, "median ms", round(info["_ms"], 1), flush=True)
    del model
    torch.cuda.empty_cache()
