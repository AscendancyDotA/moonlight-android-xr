#!/bin/bash
# ab.sh <label> [secs]: one variant on the headset. VrApi's stale counts (measure.sh), then a
# screen recording and the diorama's pulses in it (stretch.py: the picture's one side against
# the other, which a move of the head does not make). Set the variant first, e.g.
#   $ADB shell setprop debug.moonlight.diolayer 1     # the diorama as a projection again
#   $ADB shell setprop debug.moonlight.clpriority 1   # the model's OpenCL priority not asked
#   $ADB shell setprop debug.moonlight.diostall 40    # every thirtieth frame 40 ms late
# clpriority is read as the model loads: start the stream again after it. PY is a python with
# numpy, ffmpeg and ffprobe are on the path; LEFT and RIGHT are stretch.py's cells.
ADB=${ADB:-adb}
OUT=${OUT:-.}
PY=${PY:-python}
HERE=$(cd "$(dirname "$0")" && pwd -W 2>/dev/null || cd "$(dirname "$0")" && pwd)
export MSYS_NO_PATHCONV=1
L=$1; N=${2:-20}
bash "$HERE/measure.sh" "$L" 8
$ADB shell "screenrecord --time-limit $N --bit-rate 60000000 /sdcard/r15_ab.mp4" >/dev/null 2>&1
$ADB pull /sdcard/r15_ab.mp4 "$OUT/ab_$L.mp4" >/dev/null 2>&1
$PY "$HERE/stretch.py" "$OUT/ab_$L.mp4" "$L" ${LEFT:+--left $LEFT} ${RIGHT:+--right $RIGHT}
