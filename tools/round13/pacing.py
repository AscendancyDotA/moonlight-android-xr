"""Round 13: a timeline model of the GPU between the frame loop and the depth
model, to show what the diorama's "heartbeat" is and what the GPU priority
changes. NOT a measurement: the numbers in, and the scheduling rules, are
stated below; the headset's own check is the Pacing stats line and the
runtime's Stale count (adb logcat -s VrApi).

In:
  display 90 Hz, the app's frame on the GPU 5.0 ms (+0.6 ms on a new video
  frame: upsample and the depth capture), submitted phase-synced so it ends
  2 ms before the compositor latches it; video 60 fps; depth 20 maps/s;
  a ZipDepth run 18 ms on the GPU at 384 (Quest 3, upstream EdgePad notes) as
  150 dispatches, queued 1.5 ms after its capture; the stage's upload 0.3 ms,
  3 ms of CPU after the run.
Rules:
  off    one priority for all: a submitted job runs to the end of its command
         buffer before the next context's (the model's run one buffer, or
         --chunks N buffers); a new map's first frame waits on the GPU for
         the upload (glWaitSync).
  first  the frame loop's context high, the model's low: a frame job
         preempts the model at its next dispatch boundary (Meta: preemption
         only between dispatches), the upload (medium) also goes ahead of the
         model, and the frame takes a map only once its upload is done.
A refresh whose frame is not done shows the newest done frame again, turned
for the head but not moved (Meta's TimeWarp without app depth corrects
rotation only), so a point of the diorama 1 m away is off by the eyes' move
since that frame's pose. Head: 2 cm side to side at 0.5 Hz (6.3 cm/s peak).

  python pacing.py <out-dir> [--chunks 1]
"""
import json
import math
import sys

import numpy as np


def simulate(mode, seconds=3.0, hz=90.0, video=60.0, rate=20.0, frame_ms=5.0, new_ms=0.6,
             inf_ms=18.0, dispatches=150, chunks=1, upload_ms=0.3, stage_ms=3.0, lead_ms=2.0,
             tick=0.02):
    P = 1000.0 / hz
    caps, nxt = [], 0.0
    for j in range(int(seconds * video) + 1):
        tv = j * 1000.0 / video
        if tv + 1e-9 >= nxt:
            caps.append(tv)
            nxt += 1000.0 / rate
    jobs = []
    for c in caps:
        for k in range(chunks):
            jobs.append(dict(kind="model", ready=c + 1.5, left=inf_ms / chunks, prio=0, cap=c,
                             last=(k == chunks - 1), order=len(jobs)))
    nframes = int(seconds * hz)
    for k in range(1, nframes + 1):
        deadline = k * P - 1.0
        newv = math.floor(k * P * video / 1000.0) != math.floor((k - 1) * P * video / 1000.0)
        work = frame_ms + (new_ms if newv else 0.0)
        jobs.append(dict(kind="frame", k=k, ready=deadline - lead_ms - work, left=work, prio=2,
                         order=len(jobs)))
    gran = inf_ms / dispatches
    uploads = []        # dict(submit, done) in submit order
    adopted = 0         # uploads a frame has taken
    done_frames = {}
    running = None
    last_kind = None
    since_boundary = 0.0
    t = 0.0
    end = seconds * 1000.0 + 50.0
    pending = sorted(jobs, key=lambda j: j["ready"])

    def eligible(j):
        if j["ready"] > t:
            return False
        if j["kind"] == "frame" and mode == "off":
            # the first frame after a publish waits (glWaitSync) for that upload
            for u in uploads[adopted:]:
                if u["submit"] <= j["ready"] and (u["done"] is None or u["done"] > t):
                    return False
        return True

    while t < end:
        ready = []
        for j in pending:
            if j["ready"] > t:
                break
            if eligible(j):
                ready.append(j)
        if running is not None:
            preempt = False
            if mode == "first" and running["kind"] == "model" and since_boundary >= gran - 1e-9:
                since_boundary = 0.0
                if any(j["prio"] > 0 for j in ready if j is not running):
                    preempt = True
            if preempt:
                running = None
        if running is None and ready:
            if mode in ("off", "nowait"):
                # one priority: the contexts take turns at command buffer ends
                others = [j for j in ready if j["kind"] != last_kind]
                pool = others if others else ready
                running = min(pool, key=lambda j: (j["ready"], j["order"]))
            else:
                running = max(ready, key=lambda j: (j["prio"], -j["ready"], -j["order"]))
            since_boundary = 0.0
        if running is None:
            future = [j["ready"] for j in pending if j["ready"] > t]
            t = min(future) if future else t + tick
            if not pending:
                t = end
            continue
        running["left"] -= tick
        since_boundary += tick
        t += tick
        if running["left"] <= 1e-9:
            last_kind = running["kind"]
            pending.remove(running)
            if running["kind"] == "frame":
                done_frames[running["k"]] = t
                # takes every upload done by its start (first) / submitted before it (off)
                while adopted < len(uploads) and uploads[adopted]["done"] is not None \
                        and uploads[adopted]["done"] <= t:
                    adopted += 1
            elif running["kind"] == "model":
                if running["last"]:
                    u = dict(kind="upload", ready=t + stage_ms, left=upload_ms, prio=1,
                             order=len(jobs) + len(uploads), submit=t + stage_ms, done=None)
                    uploads.append(u)
                    pending.append(u)
                    pending.sort(key=lambda j: j["ready"])
            else:
                running["done"] = t
            running = None
    shown = []
    for k in range(1, nframes + 1):
        deadline = k * P - 1.0
        best = 0
        for kk in range(k, 0, -1):
            if kk in done_frames and done_frames[kk] <= deadline:
                best = kk
                break
        shown.append(best)
    return np.array(shown), np.array(caps), P


def head_x(t_ms):
    return 0.02 * math.sin(2 * math.pi * 0.5 * t_ms / 1000.0)


def main():
    out = sys.argv[1]
    chunks = 1
    if "--chunks" in sys.argv:
        chunks = int(sys.argv[sys.argv.index("--chunks") + 1])
    res = {}
    series = {}
    for mode in ("off", "first"):
        shown, caps, P = simulate(mode, chunks=chunks)
        k = np.arange(1, len(shown) + 1)
        stale = k - shown
        t = k * P
        # error of a point 1 m away: eyes' move since the shown frame's pose, in px (25 px/deg)
        err_mm = np.array([(head_x(tt) - head_x(s * P)) * 1000 if s > 0 else 0.0 for tt, s in zip(t, shown)])
        err_px = np.degrees(err_mm / 1000.0 / 1.0) * 25.0
        skip = int(0.5 * 1000 / P)
        st = stale[skip:]
        res[mode] = dict(stale_per_s=float((st > 0).sum() / (len(st) * P / 1000.0)),
                         stale_refreshes_share=float((st > 0).mean()),
                         max_err_px=float(np.abs(err_px[skip:]).max()),
                         rms_err_px=float(np.sqrt((err_px[skip:] ** 2).mean())))
        series[mode] = (t, stale, err_px, caps)
    print(json.dumps(dict(chunks=chunks, **res), indent=1))
    with open(f"{out}/pacing_model_c{chunks}.json", "w") as f:
        json.dump(dict(chunks=chunks, **res), f, indent=1)
    # the series for tools/round13/plot.py
    with open(f"{out}/pacing_model_c{chunks}.csv", "w") as f:
        f.write("t_ms,off_stale,off_err_px,first_stale,first_err_px\n")
        t0, s0, e0, caps = series["off"]
        t1, s1, e1, _ = series["first"]
        for i in range(len(t0)):
            f.write(f"{t0[i]:.3f},{s0[i]},{e0[i]:.4f},{s1[i]},{e1[i]:.4f}\n")
    with open(f"{out}/pacing_caps.csv", "w") as f:
        f.write("\n".join(f"{c:.3f}" for c in caps))


if __name__ == "__main__":
    main()
