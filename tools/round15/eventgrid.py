"""Round 15: what the diorama does at an event, as displacement vectors over a
grid of cells of its region (phase correlation per cell between the frame
before the event and each of the frames after it).

  eventgrid.py rec.mp4 x,y,w,h t0 [frames_after] [cols] [rows]
"""
import subprocess, sys
import numpy as np

video = sys.argv[1]
X, Y, W, H = (int(v) for v in sys.argv[2].split(","))
t0 = float(sys.argv[3])
after = int(sys.argv[4]) if len(sys.argv) > 4 else 14
cols = int(sys.argv[5]) if len(sys.argv) > 5 else 3
rows = int(sys.argv[6]) if len(sys.argv) > 6 else 2

out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
                      "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
t = np.array([float(l.strip().strip(",")) for l in out.splitlines() if l.strip().strip(",")])
i0 = int(np.searchsorted(t, t0)) - 3
p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", video, "-vf",
                      f"select='gte(n\\,{i0})',crop={W}:{H}:{X}:{Y},format=gray", "-fps_mode", "passthrough",
                      "-frames:v", str(after + 4), "-f", "rawvideo", "-"], stdout=subprocess.PIPE,
                     stdin=subprocess.DEVNULL)
raw = p.stdout.read()
n = len(raw) // (W * H)
fr = np.frombuffer(raw[:n * W * H], dtype=np.uint8).reshape(n, H, W).astype(np.float32)

def shift(a, b):
    win = np.outer(np.hanning(a.shape[0]), np.hanning(a.shape[1])).astype(np.float32)
    A = np.fft.rfft2((a - a.mean()) * win); B = np.fft.rfft2((b - b.mean()) * win)
    R = A.conj() * B; R /= np.abs(R) + 1e-6
    c = np.fft.irfft2(R, s=a.shape)
    h, w = c.shape
    iy, ix = np.unravel_index(np.argmax(c), c.shape)
    def sub(vm, v0, vp):
        d = vm - 2 * v0 + vp
        return 0.0 if abs(d) < 1e-12 else 0.5 * (vm - vp) / d
    dy = iy + sub(c[(iy - 1) % h, ix], c[iy, ix], c[(iy + 1) % h, ix])
    dx = ix + sub(c[iy, (ix - 1) % w], c[iy, ix], c[iy, (ix + 1) % w])
    if dy > h / 2: dy -= h
    if dx > w / 2: dx -= w
    return dx, dy

cw, ch = W // cols, H // rows
print("frames from %.3f s; each line: time, then per cell (dx,dy) px against the first frame" % t[i0])
for k in range(1, n):
    cells = []
    for r in range(rows):
        for c in range(cols):
            a = fr[0, r * ch:(r + 1) * ch, c * cw:(c + 1) * cw]
            b = fr[k, r * ch:(r + 1) * ch, c * cw:(c + 1) * cw]
            dx, dy = shift(a, b)
            cells.append("(%5.2f,%5.2f)" % (dx, dy))
    print("%.3f  %s  diff %.2f" % (t[i0 + k], " ".join(cells), float(np.abs(fr[k] - fr[k - 1]).mean())))
