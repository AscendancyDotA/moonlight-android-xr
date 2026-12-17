"""The diorama's pulse in a headset screen recording, told apart from a move of the head.

stretch.py <video> [label] [--left X,Y,W,H] [--right X,Y,W,H] [--step PX] [--rest PX]

The pulse measured in round 15 moves the diorama's one side by about a pixel
and the other by next to nothing, for one or more frames, and then goes back;
a move of the head shifts both sides alike (and everything else on show).
So: the shift of a cell at the picture's right against the frame before, less
that of a cell at its left, by phase correlation. A frame where that
difference is over --step (0.5 px) is an edge of a pulse; an out and a back
within a second make one pulse.

With the head turning or rolling the two cells do move apart, in any way of
drawing (round 16: a recording with the head moving a lot fired hundreds of
times with a picture drawn every refresh). --rest PX counts only the frames
in which the left cell itself moved less than PX, the head at rest, which is
where the pulse showed: one side still, the other a pixel out.

The cells default to where the diorama stood in the recordings of round 15
(the left eye of a 4128x2208 recording, picture at 900,1130 1020x540).
"""
import subprocess
import sys

import numpy as np


def arg(name, default):
    if name in sys.argv:
        return sys.argv[sys.argv.index(name) + 1]
    return default


def cells(video, rois):
    """Grey frames of each roi, one array per roi, and the frame times."""
    probe = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
         "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
    times = np.array([float(l.strip().strip(",")) for l in probe.splitlines() if l.strip().strip(",")])
    out = []
    for x, y, w, h in rois:
        raw = subprocess.run(
            ["ffmpeg", "-v", "error", "-i", video, "-vf", "crop=%d:%d:%d:%d,format=gray" % (w, h, x, y),
             "-fps_mode", "passthrough", "-f", "rawvideo", "-"],
            capture_output=True, stdin=subprocess.DEVNULL).stdout
        n = len(raw) // (w * h)
        out.append(np.frombuffer(raw[:n * w * h], dtype=np.uint8).reshape(n, h, w).astype(np.float32))
    n = min(len(times), *(len(o) for o in out))
    return [o[:n] for o in out], times[:n]


def shift(a, b, win):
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
    if dy > h / 2:
        dy -= h
    if dx > w / 2:
        dx -= w
    return dx, dy


def main():
    video = sys.argv[1]
    label = sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith("--") else video
    left = tuple(int(v) for v in arg("--left", "900,1130,340,270").split(","))
    right = tuple(int(v) for v in arg("--right", "1580,1130,340,270").split(","))
    step = float(arg("--step", "0.5"))
    rest = float(arg("--rest", "0"))
    (lf, rf), times = cells(video, [left, right])
    wl = np.outer(np.hanning(left[3]), np.hanning(left[2])).astype(np.float32)
    wr = np.outer(np.hanning(right[3]), np.hanning(right[2])).astype(np.float32)
    edges = []
    head = 0.0
    for i in range(1, len(times)):
        lx, ly = shift(lf[i - 1], lf[i], wl)
        rx, ry = shift(rf[i - 1], rf[i], wr)
        head += float(np.hypot(lx, ly))
        d = float(np.hypot(rx - lx, ry - ly))
        if d > step and (rest <= 0.0 or float(np.hypot(lx, ly)) < rest):
            edges.append((times[i], d))
    # An out and a back within a second are one pulse
    pulses = []
    i = 0
    while i < len(edges):
        if i + 1 < len(edges) and edges[i + 1][0] - edges[i][0] < 1.0:
            pulses.append((edges[i][0], edges[i + 1][0] - edges[i][0], max(edges[i][1], edges[i + 1][1])))
            i += 2
        else:
            pulses.append((edges[i][0], 0.0, edges[i][1]))
            i += 1
    secs = times[-1] - times[0]
    print("%s: %.1f s, %d frames; the picture's one side moved against the other by over %.1f px "
          "%d times%s: %d pulses, %.2f a second"
          % (label, secs, len(times), step, len(edges),
             " with the head at rest (under %.2f px a frame)" % rest if rest > 0.0 else "",
             len(pulses), len(pulses) / secs))
    if pulses:
        print("  at s: " + " ".join("%.2f" % p[0] for p in pulses))
        print("  lasting ms: " + " ".join("%.0f" % (p[1] * 1000) for p in pulses))
        print("  px: " + " ".join("%.2f" % p[2] for p in pulses))
    print("  the left cell moved %.1f px in all (the head's part)" % head)


main()
