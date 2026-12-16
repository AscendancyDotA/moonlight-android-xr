"""A 4 s Palworld stability clip from the owner's recordings (96 frames at 24 per second, 960 wide PNG) for
tools/round12 stability numbers. Training frames within 60 s of it are left out (train12.py --exclude-file).
  /e/dev/iw3py.sh tools/round12/make_clip.py <video> <start s> <out dir> [--frames 96 --fps 24]
"""
import os
import sys

import av
from PIL import Image

src, start, out = sys.argv[1], float(sys.argv[2]), sys.argv[3]
n = int(sys.argv[sys.argv.index("--frames") + 1]) if "--frames" in sys.argv else 96
fps = float(sys.argv[sys.argv.index("--fps") + 1]) if "--fps" in sys.argv else 24.0
os.makedirs(os.path.join(out, "img"), exist_ok=True)
c = av.open(src)
v = c.streams.video[0]
c.seek(int(start / v.time_base), stream=v, backward=True, any_frame=False)
k = 0
for fr in c.decode(v):
    t = float(fr.pts * v.time_base)
    if t < start + k / fps:
        continue
    im = fr.to_image()
    im = im.resize((960, int(round(im.height * 960 / im.width / 2)) * 2), Image.BILINEAR)
    im.save(os.path.join(out, "img", "f%03d.png" % (k + 1)))
    k += 1
    if k >= n:
        break
print("wrote", k, "frames from", src, "at", start)
