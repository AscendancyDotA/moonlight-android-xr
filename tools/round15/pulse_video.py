"""Round 15: the pulse as the display shows it, from a screenrecord of the Quest.

The recording is the composited display (both eyes, after the lens warp and
the compositor's reprojection). In regions of one eye the picture's motion
from frame to frame is measured by phase correlation: the diorama's content
(a projection layer the app draws) against a panel the compositor places
itself (a quad layer, exact every refresh). What the diorama moves against
the panel is what the viewer sees it do in the room; a stale diorama frame
shows as it drifting off with the head and snapping back.

  pulse_video.py rec.mp4 --dio x,y,w,h --ref x,y,w,h [--csv out.csv]
"""
import subprocess, sys, json, math
import numpy as np

def args():
    a = sys.argv[1:]
    o = {"video": a[0]}
    i = 1
    while i < len(a):
        o[a[i].lstrip("-")] = a[i + 1]
        i += 2
    return o

def frames(video, roi):
    x, y, w, h = roi
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", video, "-vf", f"crop={w}:{h}:{x}:{y},format=gray",
                          "-fps_mode", "passthrough", "-f", "rawvideo", "-"], stdout=subprocess.PIPE,
                         stdin=subprocess.DEVNULL)
    n = w * h
    while True:
        b = p.stdout.read(n)
        if len(b) < n:
            break
        yield np.frombuffer(b, dtype=np.uint8).reshape(h, w).astype(np.float32)

def pts(video):
    out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
                          "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
    return [float(l.strip().strip(",")) for l in out.splitlines() if l.strip().strip(",")]

def shift(a, b, win):
    """b's content relative to a's, pixels (dx, dy), by phase correlation with a parabolic peak."""
    A = np.fft.rfft2((a - a.mean()) * win)
    B = np.fft.rfft2((b - b.mean()) * win)
    R = A.conj() * B
    R /= np.abs(R) + 1e-6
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
    return dx, dy, float(c[iy, ix])

def track(video, roi):
    win = None
    prev = None
    out = []
    for f in frames(video, roi):
        if win is None:
            win = np.outer(np.hanning(f.shape[0]), np.hanning(f.shape[1])).astype(np.float32)
        if prev is not None:
            out.append(shift(prev, f, win))
        prev = f
    return np.array(out)

def main():
    o = args()
    dio = tuple(int(v) for v in o["dio"].split(","))
    ref = tuple(int(v) for v in o["ref"].split(","))
    t = np.array(pts(o["video"]))
    d = track(o["video"], dio)
    r = track(o["video"], ref)
    n = min(len(d), len(r), len(t) - 1)
    d, r, t = d[:n], r[:n], t[:n + 1]
    dt = np.diff(t)[:n]
    rel = d[:, :2] - r[:, :2]
    mag = np.hypot(rel[:, 0], rel[:, 1])
    # A frame the recorder repeated has both regions at rest: left out
    same = (np.hypot(d[:, 0], d[:, 1]) < 0.02) & (np.hypot(r[:, 0], r[:, 1]) < 0.02)
    ok = ~same & (d[:, 2] > 0.05) & (r[:, 2] > 0.05)
    secs = t[-1] - t[0]
    # The diorama's place against the panel over time (the sum of the moves),
    # with the slow true parallax taken out by a moving median over 0.5 s
    pos = np.cumsum(np.where(ok[:, None], rel, 0.0), axis=0)
    k = max(3, int(0.5 / np.median(dt)) | 1)
    pad = k // 2
    pp = np.pad(pos, ((pad, pad), (0, 0)), mode="edge")
    base = np.stack([np.median(pp[i:i + k], axis=0) for i in range(n)])
    dev = np.hypot(*(pos - base).T)
    jump = mag[ok]
    thr = 1.0
    spikes = int(((mag > thr) & ok).sum())
    print("%s: %d frames in %.1f s (%.0f a second), %d measured" % (o.get("label", o["video"]), n, secs, n / secs, ok.sum()))
    print("  head: the panel moved %.2f px a frame (rms) on the display" % np.sqrt((r[ok, 0] ** 2 + r[ok, 1] ** 2).mean()))
    print("  diorama against the panel, px a frame: rms %.3f  p95 %.2f  p99 %.2f  max %.2f"
          % (np.sqrt((jump ** 2).mean()), np.percentile(jump, 95), np.percentile(jump, 99), jump.max()))
    print("  jumps over %.1f px: %d (%.2f a second)" % (thr, spikes, spikes / secs))
    print("  diorama off its place against the panel, px: rms %.3f  p99 %.2f  max %.2f"
          % (np.sqrt((dev ** 2).mean()), np.percentile(dev, 99), dev.max()))
    if "csv" in o:
        with open(o["csv"], "w") as f:
            f.write("t,dio_dx,dio_dy,ref_dx,ref_dy,rel,dev,ok\n")
            for i in range(n):
                f.write("%.4f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d\n" % (t[i + 1], d[i, 0], d[i, 1], r[i, 0], r[i, 1],
                                                                 mag[i], dev[i], ok[i]))

main()
