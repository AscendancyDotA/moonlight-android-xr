#!/bin/bash
# cpu.sh <label> [secs]: the CPU time each thread of the app took over that long, ms a second
ADB=${ADB:-adb}
OUT=${OUT:-.}
PKG=${PKG:-com.gilleece.moonlightxr.debug}
export MSYS_NO_PATHCONV=1
L=$1; N=${2:-20}
snap() { $ADB shell "P=\$(pidof $PKG); for t in /proc/\$P/task/*; do echo \"\$(cat \$t/stat 2>/dev/null)\"; done"; }
snap > "$OUT/cpu_${L}_a.txt"; sleep $N; snap > "$OUT/cpu_${L}_b.txt"
python - "$OUT/cpu_${L}_a.txt" "$OUT/cpu_${L}_b.txt" $N "$L" <<'PY'
import sys,re
def rd(p):
    d={}
    for line in open(p,errors="replace"):
        m=re.match(r"(\d+) \((.*)\) (.*)",line.strip())
        if not m: continue
        f=m[3].split()
        d[m[1]]=(m[2],int(f[11])+int(f[12]))   # utime+stime, ticks of 10 ms
    return d
a,b=rd(sys.argv[1]),rd(sys.argv[2]); n=float(sys.argv[3])
by={}
for tid,(name,t) in b.items():
    if tid in a: by[name]=by.get(name,0)+(t-a[tid][1])*10.0/n
top=sorted(by.items(),key=lambda x:-x[1])[:14]
print("%s: all threads %.0f ms of CPU a second; "%(sys.argv[4],sum(by.values()))+", ".join("%s %.0f"%(k,v) for k,v in top if v>=1))
PY
