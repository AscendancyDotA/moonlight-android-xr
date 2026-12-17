#!/bin/bash
# measure.sh <label> [secs]: one stretch of a running session on the headset. The compositor's
# own per second line (logcat VrApi: frames shown, stale ones, the app's GPU time, GPU load) and
# the app's depth stage lines (inference ms and maps a second), summed up. ADB is the adb
# command with the headset's serial, OUT where the raw lines are kept. Set the variant first:
#   $ADB shell setprop debug.moonlight.refresh 72     # the display rate, 0 automatic again
#   $ADB shell setprop debug.moonlight.diorate 1      # a diorama picture every refresh, 0 the setting
#   $ADB shell setprop debug.moonlight.passthrough 0  # the void, '' the setting again
ADB=${ADB:-adb}
OUT=${OUT:-.}
export MSYS_NO_PATHCONV=1
L=$1; N=${2:-14}
timeout $((N + 1)) $ADB logcat -T 1 2>/dev/null | grep -a "FPS=\|Depth stage" > "$OUT/m_$L.txt"
python - "$OUT/m_$L.txt" "$L" <<'PY'
import re, sys
rows = []; inf = []; rate = []
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"FPS=(\d+)/(\d+).*?Stale=(\d+),Stale2/5/10/max=(\d+)/(\d+)/(\d+)/(\d+).*?App=([\d.]+)ms.*?CPU&GPU=([\d.]+)ms.*?GPU%=([\d.]+)", line)
    if m: rows.append([float(x) for x in m.groups()])
    m = re.search(r"inference ([\d.]+) ms.*?worst ([\d.]+) ms.*?([\d.]+) maps/s", line)
    if m: inf.append(float(m[1])); rate.append(float(m[3]))
if not rows: print(sys.argv[2], "no VrApi lines"); sys.exit()
n = len(rows); avg = lambda i: sum(r[i] for r in rows) / n
med = lambda a: sorted(a)[len(a)//2] if a else float("nan")
print("%-26s FPS %.1f/%d | stale/s %.1f max run %d | App %.2f ms GPU %.0f%% | inference %.0f ms (n=%d), %.1f maps/s"
      % (sys.argv[2], avg(0), rows[-1][1], avg(2), max(r[6] for r in rows), avg(7), avg(9) * 100, med(inf), len(inf), med(rate)))
PY
