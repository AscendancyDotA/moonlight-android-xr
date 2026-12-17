"""Round 15: the pulse on the recorded display.

How much the diorama's region of a screenrecord of the Quest changes from
frame to frame (mean absolute difference of grey levels), against a control
region of the room. A frame that changes far more than the recording's noise
is a step. A pulse is the picture going somewhere and coming back: two or
more steps inside 250 ms. One step alone is the picture changing for good (a
new depth map, the stream's own picture, the head).

  pulses.py rec.mp4 x,y,w,h [label]
"""
import subprocess, sys
import numpy as np

video = sys.argv[1]
X, Y, W, H = (int(v) for v in sys.argv[2].split(","))
label = sys.argv[3] if len(sys.argv) > 3 else video

p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", video, "-vf", f"crop={W}:{H}:{X}:{Y},format=gray",
                      "-fps_mode", "passthrough", "-f", "rawvideo", "-"], stdout=subprocess.PIPE,
                     stdin=subprocess.DEVNULL)
pipe = p.stdout
assert pipe is not None
n = W * H
prev = None
e = []
while True:
    b = pipe.read(n)
    if len(b) < n:
        break
    f = np.frombuffer(b, dtype=np.uint8).astype(np.int16)
    if prev is not None:
        e.append(float(np.abs(f - prev).mean()))
    prev = f
out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "frame=pts_time",
                      "-of", "csv=p=0", video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stdout
t = np.array([float(l.strip().strip(",")) for l in out.splitlines() if l.strip().strip(",")])
e = np.array(e)
m = min(len(e), len(t) - 1)
e = e[:m]
ts = t[1:m + 1]
med = float(np.median(e))
mad = float(np.median(np.abs(e - med))) + 1e-6
thr = max(med + 8 * mad, 3.0 * med)
steps = np.where(e > thr)[0]
events = []
for i in steps:
    if events and ts[i] - ts[events[-1][-1]] <= 0.25:
        events[-1].append(i)
    else:
        events.append([i])
pulses = [ev for ev in events if len(ev) >= 2 and ts[ev[-1]] - ts[ev[0]] >= 0.015]
singles = [ev for ev in events if ev not in pulses]
secs = ts[-1] - ts[0]
print("%s: %.1f s, %d frames; noise %.2f levels a frame, a step is over %.2f" % (label, secs, m, med, thr))
print("  pulses (out and back): %d, %.2f a second; lasting ms: %s" % (
    len(pulses), len(pulses) / secs, " ".join("%.0f" % ((ts[ev[-1]] - ts[ev[0]]) * 1000) for ev in pulses[:30])))
print("  at s: " + " ".join("%.2f" % ts[ev[0]] for ev in pulses[:40]))
print("  single steps: %d, at s: %s" % (len(singles), " ".join("%.2f" % ts[ev[0]] for ev in singles[:30])))
