"""Round 15: how much a region of the recorded display changes from frame to
frame (mean absolute difference of grey levels), for the diorama's region and
a control region, with the spikes listed in time. Anything the eye would see
as a pulse (a shift, a zoom, a flash) is a spike here, whatever its shape.

  diffenergy.py rec.mp4 x,y,w,h [x,y,w,h ...]
"""
import subprocess, sys
import numpy as np

video = sys.argv[1]
rois = [tuple(int(v) for v in a.split(",")) for a in sys.argv[2:]]

def frames(roi):
    x, y, w, h = roi
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", video, "-vf", f"crop={w}:{h}:{x}:{y},format=gray",
                          "-fps_mode", "passthrough", "-f", "rawvideo", "-"], stdout=subprocess.PIPE,
                         stdin=subprocess.DEVNULL)
    n = w * h
    out = p.stdout
    while True:
        b = out.read(n)
        if len(b) < n:
            break
        yield np.frombuffer(b, dtype=np.uint8).reshape(h, w).astype(np.int16)

def pts():
    out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
                          "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
    return np.array([float(l.strip().strip(",")) for l in out.splitlines() if l.strip().strip(",")])

t = pts()
for roi in rois:
    prev = None
    e = []
    for f in frames(roi):
        if prev is not None:
            e.append(float(np.abs(f - prev).mean()))
        prev = f
    e = np.array(e)
    n = min(len(e), len(t) - 1)
    e = e[:n]
    med = float(np.median(e))
    mad = float(np.median(np.abs(e - med))) + 1e-6
    spikes = np.where(e > med + 8 * mad)[0]
    # spikes closer than 80 ms are one event
    events = []
    for i in spikes:
        if not events or t[i + 1] - t[events[-1][-1] + 1] > 0.08:
            events.append([i])
        else:
            events[-1].append(i)
    print("%s: %d frames, change per frame median %.3f levels, p95 %.3f, max %.3f; %d events over the noise"
          % (roi, n, med, float(np.percentile(e, 95)), float(e.max()), len(events)))
    print("   events at s (peak levels): " + "  ".join("%.2f(%.2f)" % (t[ev[0] + 1], e[ev].max()) for ev in events[:40]))
