"""ZipDepth on the desktop GPU with its picture summary: the raw map the app gets and the means over the picture of the
encoder's two deepest feature maps (stage 3 after the cross scale, 192 channels; stage 4 after SPPF and the cross
scale, 384), 576 numbers that tools/convert_zipdepth_resizable.py exports as the model's second output.

Input sizing as the app's DepthInput / tools/metric/zip.py: short side S, long side the picture's aspect rounded to
a multiple of 32 (<= 4:1), PIL BOX resize, RGB 0..1.
"""
import os
import sys

import numpy as np
import torch
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_DIR = os.path.join(HERE, "..", "build", "ZipDepth")
CHECKPOINT = os.path.join(REPO_DIR, "checkpoints", "zipdepth_base.pth")
EMBED = 576


def app_size(w0, h0, short):
    if w0 >= h0:
        return min(4 * short, max(32, int(round(short * w0 / h0 / 32.0)) * 32)), short
    return short, min(4 * short, max(32, int(round(short * h0 / w0 / 32.0)) * 32))


def app_input(im, short):
    w, h = app_size(*im.size, short)
    return np.asarray(im.resize((w, h), Image.BOX), np.float32) / 255.0


class ZipEmbed(torch.nn.Module):
    """(depth 1xHxW, summary 576) from RGB 0..1, N x 3 x H x W."""

    def __init__(self, model):
        super().__init__()
        self.model = model

    def forward(self, x):
        m = self.model
        s_half, feats = m.encoder((x - m.mean) / m.std)
        depth = m.decoder(s_half, feats, x.shape[2:])
        s3, s4 = feats[2], feats[3]
        return depth, torch.cat([s3.mean((2, 3)), s4.mean((2, 3))], 1)


def load(device="cuda"):
    sys.path.insert(0, REPO_DIR)
    from zipdepth.model.architecture import create_model
    from zipdepth.utils.model_utils import fuse_remaining_conv_bn, strip_state_dict_prefixes
    model = create_model(variant="base", global_mode="balanced", upsample_unfold=True)
    ck = torch.load(CHECKPOINT, map_location="cpu", weights_only=True)
    sd = strip_state_dict_prefixes(ck.get("model_state_dict", ck))
    model.load_state_dict(sd, strict=False)
    model = model.eval()
    model.fuse_for_inference()
    fuse_remaining_conv_bn(model)
    return ZipEmbed(model).to(device).eval()
