#!/bin/bash
# measure.sh <label> [secs]: the headset compositor's own per second line (logcat VrApi) for that
# long, summed up: frames shown, stale ones (a frame shown again because the next came late) and
# their runs. ADB is the adb command with the headset's serial, OUT where the lines are kept.
ADB=${ADB:-adb}
OUT=${OUT:-.}
export MSYS_NO_PATHCONV=1
L=$1; N=${2:-8}
timeout $((N + 1)) $ADB logcat -T 1 -s VrApi:I 2>/dev/null | grep "FPS=" > "$OUT/vrapi_$L.txt"
python - "$OUT/vrapi_$L.txt" "$L" <<'EOF'
import re, sys
rows = []
for line in open(sys.argv[1], errors="replace"):
    m = re.search(r"FPS=(\d+)/(\d+).*?Stale=(\d+),Stale2/5/10/max=(\d+)/(\d+)/(\d+)/(\d+).*?App=([\d.]+)ms.*?CPU&GPU=([\d.]+)ms.*?GPU%=([\d.]+)", line)
    if m:
        rows.append([float(x) for x in m.groups()])
if not rows:
    print(sys.argv[2], "no VrApi lines"); sys.exit()
n = len(rows)
avg = lambda i: sum(r[i] for r in rows) / n
print("%-22s %2d s | FPS %.1f/%d | Stale/s %.1f | runs>=2/5/10 per s %.1f/%.1f/%.1f | longest stale run: mean %.1f max %d | App %.2f ms, CPU&GPU %.2f ms, GPU %.0f%%"
      % (sys.argv[2], n, avg(0), rows[0][1], avg(2), avg(3), avg(4), avg(5), avg(6), max(r[6] for r in rows), avg(7), avg(8), avg(9) * 100))
EOF
