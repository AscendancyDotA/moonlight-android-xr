"""Round 15: where a thread sleeps, from `simpleperf record --trace-offcpu -g`
read back with `simpleperf report-sample --show-callchain`.

Each time the thread is switched out the sample carries its call chain; the
next switch back in gives how long it slept. Summed per the first of our own
calls in the chain (the OpenXR call, or a libxr-renderer address to feed
llvm-addr2line), with the long sleeps listed in order.

  offcpu.py samples.txt [long_ms]
"""
import sys, re, collections

path = sys.argv[1]
LONG = float(sys.argv[2]) if len(sys.argv) > 2 else 10.0
KEYS = ["xrWaitFrame", "xrBeginFrame", "xrEndFrame", "xrWaitSwapchainImage", "xrAcquireSwapchainImage",
        "xrReleaseSwapchainImage", "xrLocateViews", "xrLocateSpace", "xrSyncActions", "glClientWaitSync",
        "glFinish", "glReadPixels", "glMapBufferRange", "eglSwapBuffers", "updateTexImage", "glFlush",
        "glGetQueryObject", "glTexSubImage2D", "glDrawElements", "glDrawArrays", "glClear"]
recs = []
cur = None
for line in open(path, errors="replace"):
    s = line.rstrip("\r\n")
    if s.startswith("sample:"):
        cur = {"kind": "sample", "syms": [], "ours": []}
        recs.append(cur)
    elif s.startswith("context_switch:"):
        cur = {"kind": "switch"}
        recs.append(cur)
    elif cur is not None:
        t = s.strip()
        if t.startswith("time:"):
            cur["time"] = int(t.split()[1])
        elif t.startswith("switch_on:"):
            cur["on"] = t.endswith("true")
        elif t.startswith("event_type:") and cur["kind"] == "sample":
            cur["event"] = t.split()[1]
        elif t.startswith("symbol:") and cur["kind"] == "sample":
            cur["syms"].append(t[8:])
        elif t.startswith("vaddr_in_file:") and cur["kind"] == "sample":
            cur["_v"] = t.split()[1]
        elif t.startswith("file:") and cur["kind"] == "sample":
            if "libxr-renderer" in t:
                cur["ours"].append(cur.get("_v"))

def label(r):
    for s in r["syms"]:
        for k in KEYS:
            if k in s:
                site = r["ours"][0] if r["ours"] else "?"
                return k + (" @+" + site if k in ("xrWaitSwapchainImage", "glClientWaitSync") else "")
    for s in r["syms"]:
        if s.startswith("Java_"):
            return s.replace("Java_com_limelight_binding_video_XrRenderer_", "") + " (other)"
    return "other"

tot = collections.Counter(); cnt = collections.Counter(); longs = []
t0 = None; t1 = None
for i, r in enumerate(recs):
    if "time" in r:
        t0 = r["time"] if t0 is None else t0
        t1 = r["time"]
    if r["kind"] == "sample" and r.get("event") == "sched:sched_switch":
        j = i + 1
        while j < len(recs) and not (recs[j]["kind"] == "switch" and recs[j].get("on")):
            j += 1
        if j >= len(recs):
            break
        d = (recs[j]["time"] - r["time"]) / 1e6
        k = label(r)
        tot[k] += d; cnt[k] += 1
        if d >= LONG:
            longs.append(((r["time"] - t0) / 1e9, d, k))
secs = (t1 - t0) / 1e9
print("%.1f s of the thread; asleep in:" % secs)
for k, v in tot.most_common(14):
    print("  %-46s %8.1f ms  %5.1f%%  %5d times  mean %.2f ms" % (k, v, v / secs / 10, cnt[k], v / cnt[k]))
print("sleeps of %.0f ms and over, not counting xrWaitFrame's own pacing:" % LONG)
for t, d, k in longs:
    if not k.startswith("xrWaitFrame") or d > 14:
        print("  at %6.3f s  %6.1f ms  %s" % (t, d, k))
