"""Round 15: a pulse as pictures. From a screenrecord, the frame before a time,
the frame the display changed at and one after it settled, one eye's part,
side by side with the differences amplified, as a PNG.

  pulseshot.py rec.mp4 t out.png [x,y,w,h] [gain]
"""
import subprocess, sys
import numpy as np

video = sys.argv[1]; t0 = float(sys.argv[2]); out = sys.argv[3]
X, Y, W, H = (int(v) for v in (sys.argv[4] if len(sys.argv) > 4 else "0,0,2064,2208").split(","))
gain = float(sys.argv[5]) if len(sys.argv) > 5 else 8.0
o = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
                    "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
t = np.array([float(l.strip().strip(",")) for l in o.splitlines() if l.strip().strip(",")])
i0 = max(int(np.searchsorted(t, t0)) - 6, 0)
N = 40
p = subprocess.run(["ffmpeg", "-v", "error", "-i", video, "-vf",
                    f"select='gte(n\\,{i0})',crop={W}:{H}:{X}:{Y},format=gray", "-fps_mode", "passthrough",
                    "-frames:v", str(N), "-f", "rawvideo", "-"], capture_output=True, stdin=subprocess.DEVNULL)
n = len(p.stdout) // (W * H)
fr = np.frombuffer(p.stdout[:n * W * H], dtype=np.uint8).reshape(n, H, W).astype(np.float32)
d = np.array([np.abs(fr[k] - fr[k - 1]).mean() for k in range(1, n)])
k = int(np.argmax(d)) + 1          # the frame the display changed at
print("frames from %.3f s; change per frame: %s" % (t[i0], " ".join("%.2f" % v for v in d)))
print("picked the change at %.3f s (frame %d of the window)" % (t[i0 + k], k))
before, during = fr[k - 1], fr[k]
diff = np.clip(np.abs(during - before) * gain, 0, 255)
sheet = np.concatenate([before, during, diff], axis=1).astype(np.uint8)
raw = sheet.tobytes()
subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "gray", "-s",
                "%dx%d" % (sheet.shape[1], sheet.shape[0]), "-i", "-", "-frames:v", "1", out], input=raw,
               stdin=None)
print("wrote", out, sheet.shape)
