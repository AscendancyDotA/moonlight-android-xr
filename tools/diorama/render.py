"""Renders the diorama of a picture and its depth map from three viewpoints.

    python tools/diorama/render.py <picture.png> <depth.npy|depth.f32|flat> <out-dir> [name]
        [--grid 256] [--relief 0.3] [--cut 0.06] [--curve 0] [--back 2] [--box 0]
        [--plane 0.5] [--flatten 0] [--box-width 2] [--sharpen 0] [--short 288]
        [--dw W --dh H] [--blur]

The depth map is a model's raw inverse depth (bigger is nearer, any scale):
an .npy at any size, resized to the size the app would run the depth model
at (short side --short, the picture's aspect, multiples of 32), or a raw
.f32 of --dw by --dh floats top row first as the model hands it (the first
map of tools/round7/still_maps.py's files), or the word flat for a map with
no depth at all. render_diorama.c builds the app's own mesh (xr_diorama.c)
from it and rasterises it in software. Writes diorama_<name>_<view>.png and a
sheet of the three, diorama_<name>.png.

Round 10: --range M,K runs the app's depth range mode M (RANGE_MODE_, 3 the
learned shift) with metric use K on the raw map, as the stage thread does,
and scales the relief by its share; --persp P,S,F,R,A sets the World page:
projection (0 relief, 1 perspective), strength 0..1, field of view in
degrees, far to near ratio and anchor (0 back, 1 camera, 2 middle).

--blur instead draws one eye's view as the headset's display shows it, the
flat screen's quad layer, round 6's diorama and round 7's, and writes crops
of each side by side, blur_<name>.png, plus the three whole views.

Needs numpy and Pillow, and zig to build the renderer the first time.
"""
import argparse
import os
import subprocess
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(REPO, 'app', 'src', 'main', 'jni', 'xr-renderer')
STUBS = os.path.join(REPO, 'app', 'src', 'test', 'cpp', 'stubs')


def build(exe):
    sources = [os.path.join(HERE, 'render_diorama.c'), os.path.join(SRC, 'xr_diorama.c'),
               os.path.join(SRC, 'xr_depthmap.c'), os.path.join(SRC, 'xr_depthrange.c')]
    headers = [os.path.join(SRC, n) for n in ('xr_diorama.h', 'xr_depthmap.h', 'xr_shared.h',
                                              'xr_depthrange.h', 'xr_rangenet.h')]
    if os.path.exists(exe) and all(os.path.getmtime(exe) > os.path.getmtime(s)
                                   for s in sources + headers):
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
    ap.add_argument('--back', type=int, default=2)
    ap.add_argument('--box', type=float, default=0.0)
    ap.add_argument('--plane', type=float, default=0.5)
    ap.add_argument('--flatten', type=float, default=0.0)
    ap.add_argument('--box-width', type=int, default=2)
    ap.add_argument('--sharpen', type=float, default=0.0)
    ap.add_argument('--short', type=int, default=288)
    ap.add_argument('--dw', type=int, default=0)
    ap.add_argument('--dh', type=int, default=0)
    ap.add_argument('--blur', action='store_true')
    # Round 8: the map is already 0..1 from a range mode (no stretch here),
    # and the third view looks along the object from the side
    ap.add_argument('--prenorm', action='store_true')
    ap.add_argument('--side', action='store_true')
    ap.add_argument('--range', default=None)
    ap.add_argument('--persp', default=None)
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
    if a.depth == 'flat':
        dw, dh = shaped(a.short, pic.width, pic.height)
        depth = np.zeros((dh, dw), np.float32)
    elif a.depth.endswith('.f32'):
        dw, dh = a.dw, a.dh
        depth = np.fromfile(a.depth, np.float32, count=dw * dh).reshape(dh, dw)
    else:
        raw = np.load(a.depth).astype(np.float32)
        dw, dh = shaped(a.short, pic.width, pic.height)
        if raw.shape == (dh, dw):
            # Already at the app's size: no resample, so a pre-mapped map
            # keeps its exact values
            depth = raw
        else:
            depth = np.asarray(Image.fromarray(raw).resize((dw, dh), Image.Resampling.BILINEAR),
                               dtype=np.float32)
    depth_path = os.path.join(work, name + '.f32')
    depth.tofile(depth_path)

    prefix = os.path.join(work, 'diorama_' + name)
    args = [exe, pic_path, str(pic.width), str(pic.height), depth_path, str(dw), str(dh), prefix]
    if a.blur:
        args.append('blur')
    args += [str(a.grid), str(a.relief), str(a.cut), str(a.curve), str(a.back), str(a.box),
             str(a.plane), str(a.flatten), str(a.box_width), str(a.sharpen)]
    env = dict(os.environ)
    if a.prenorm:
        env['DIORAMA_PRENORM'] = '1'
    if a.side:
        env['DIORAMA_SIDE'] = '1'
    if a.range:
        env['DIORAMA_RANGE'] = a.range
    if a.persp:
        env['DIORAMA_PERSP'] = a.persp
    out = subprocess.run(args, capture_output=True, text=True, env=env)
    sys.stdout.write(out.stdout)
    if out.returncode != 0:
        sys.stderr.write(out.stderr)
        sys.exit(out.returncode)

    if a.blur:
        shots = []
        for kind, label in (('screen', 'flat screen (quad layer)'),
                            ('round6', 'round 6 diorama'), ('round7', 'round 7 diorama')):
            im = Image.open(prefix + '_' + kind + '.ppm')
            im.save(os.path.join(a.out, 'blur_%s_%s_full.png' % (name, kind)))
            shots.append((im, label))
        # The editor's text, top left of the picture: the picture's place on
        # the display from the flat render's lit pixels
        lit = np.asarray(shots[0][0]).sum(2) > 0
        ys, xs = np.nonzero(lit)
        x0, y0, x1, y1 = xs.min(), ys.min(), xs.max(), ys.max()
        pw, ph = x1 - x0, y1 - y0
        box = (int(x0 + pw * 0.07), int(y0 + ph * 0.10), int(x0 + pw * 0.07) + 300,
               int(y0 + ph * 0.10) + 200)
        crops = [(im.crop(box).resize((900, 600), Image.Resampling.NEAREST), label)
                 for im, label in shots]
        sheet = Image.new('RGB', (900 * 3 + 40, 650), (20, 20, 24))
        draw = ImageDraw.Draw(sheet)
        for i, (c, label) in enumerate(crops):
            sheet.paste(c, (i * 920, 40))
            draw.text((i * 920 + 10, 10), label + ' - display pixels x3', fill=(240, 240, 240))
        sheet.save(os.path.join(a.out, 'blur_%s.png' % name))
        print('wrote', os.path.join(a.out, 'blur_%s.png' % name))
        return

    views = []
    for view in ('left', 'front', 'side' if a.side else 'right'):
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
