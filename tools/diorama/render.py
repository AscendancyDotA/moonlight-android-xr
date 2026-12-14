"""Renders the diorama of a picture and its depth map from three viewpoints.

    python tools/diorama/render.py <picture.png> <depth.npy> <out-dir> [name]
        [--grid 256] [--relief 0.3] [--cut 0.06] [--curve 0] [--back 1] [--box 1]
        [--short 288]

The depth map is a model's raw inverse depth (bigger is nearer, any scale),
resized to the size the app would run the depth model at (short side --short,
the picture's aspect, multiples of 32) and handed with the picture to
render_diorama.c, which builds the app's own mesh (xr_diorama.c) and
rasterises it in software. Writes diorama_<name>_<view>.png and a sheet of
the three, diorama_<name>.png. Needs numpy and Pillow, and zig to build the
renderer the first time.
"""
import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(REPO, 'app', 'src', 'main', 'jni', 'xr-renderer')
STUBS = os.path.join(REPO, 'app', 'src', 'test', 'cpp', 'stubs')


def build(exe):
    sources = [os.path.join(HERE, 'render_diorama.c'), os.path.join(SRC, 'xr_diorama.c'),
               os.path.join(SRC, 'xr_depthmap.c')]
    if os.path.exists(exe) and all(os.path.getmtime(exe) > os.path.getmtime(s) for s in sources):
        return
    subprocess.check_call(['zig', 'cc', '-O2', '-std=gnu11', '-I' + STUBS, '-I' + SRC, '-o', exe]
                          + sources)


def shaped(short, w, h):
    """The app's depth input: short side `short`, the long side following, multiples of 32."""
    if w >= h:
        return max(32, round(short * w / h / 32) * 32), short
    return short, max(32, round(short * h / w / 32) * 32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('picture')
    ap.add_argument('depth')
    ap.add_argument('out')
    ap.add_argument('name', nargs='?')
    ap.add_argument('--grid', type=int, default=256)
    ap.add_argument('--relief', type=float, default=0.3)
    ap.add_argument('--cut', type=float, default=0.06)
    ap.add_argument('--curve', type=float, default=0.0)
    ap.add_argument('--back', type=int, default=1)
    ap.add_argument('--box', type=int, default=1)
    ap.add_argument('--short', type=int, default=288)
    a = ap.parse_args()
    name = a.name or os.path.splitext(os.path.basename(a.picture))[0]
    os.makedirs(a.out, exist_ok=True)
    work = os.path.join(a.out, 'work')
    os.makedirs(work, exist_ok=True)
    exe = os.path.join(work, 'render_diorama.exe' if os.name == 'nt' else 'render_diorama')
    build(exe)

    pic = Image.open(a.picture).convert('RGB')
    pic_path = os.path.join(work, name + '.rgb')
    np.asarray(pic, dtype=np.uint8).tofile(pic_path)
    raw = np.load(a.depth).astype(np.float32)
    dw, dh = shaped(a.short, pic.width, pic.height)
    depth = np.asarray(Image.fromarray(raw).resize((dw, dh), Image.Resampling.BILINEAR), dtype=np.float32)
    depth_path = os.path.join(work, name + '.f32')
    depth.tofile(depth_path)

    prefix = os.path.join(work, 'diorama_' + name)
    args = [exe, pic_path, str(pic.width), str(pic.height), depth_path, str(dw), str(dh), prefix,
            str(a.grid), str(a.relief), str(a.cut), str(a.curve), str(a.back), str(a.box)]
    out = subprocess.run(args, capture_output=True, text=True)
    sys.stdout.write(out.stdout)
    if out.returncode != 0:
        sys.stderr.write(out.stderr)
        sys.exit(out.returncode)
    views = []
    for view in ('left', 'front', 'right'):
        im = Image.open(prefix + '_' + view + '.ppm')
        path = os.path.join(a.out, 'diorama_%s_%s.png' % (name, view))
        im.save(path)
        views.append(im)
    sheet = Image.new('RGB', (sum(v.width for v in views) // 2, views[0].height // 2))
    x = 0
    for v in views:
        small = v.resize((v.width // 2, v.height // 2), Image.Resampling.LANCZOS)
        sheet.paste(small, (x, 0))
        x += small.width
    sheet.save(os.path.join(a.out, 'diorama_%s.png' % name))
    print('depth map %dx%d, wrote %s' % (dw, dh, os.path.join(a.out, 'diorama_%s*.png' % name)))


if __name__ == '__main__':
    main()
