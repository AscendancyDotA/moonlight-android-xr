#!/usr/bin/env bash
# Round 7's desktop pictures: convergence (screen plane at the front, centre
# and back), the box, the flat-check of round 6's U finding, all through
# tools/diorama/render.py. Run from anywhere with the iw3 venv's python
# (numpy, Pillow) and zig on the PATH.
#   bash tools/round7/pictures.sh <python> <round7-scratch-dir>
set -e
PY="$1"
R="$2"
# Native Windows path under git-bash (pwd -W), plain pwd elsewhere
HERE="$(cd "$(dirname "$0")" && (pwd -W 2>/dev/null || pwd))"
T="$HERE/../diorama/render.py"
SINTEL="$R/../round3/sintel_16x9.png"
SINTEL_D="$R/../round3/sintel_16x9_da2l.npy"

# Convergence: which depth sits on the screen plane. The box (60 %) shows
# where the screen plane and the far plane are.
for p in 0 0.5 1; do
  "$PY" "$T" "$SINTEL" "$SINTEL_D" "$R/pics" "plane_${p}" --plane "$p" --box 0.6 --relief 0.3
done
# Backdrop off and blurred, the box off and at 30 %
"$PY" "$T" "$SINTEL" "$SINTEL_D" "$R/pics" backdrop_off --back 0 --box 0
"$PY" "$T" "$SINTEL" "$SINTEL_D" "$R/pics" box30 --box 0.3 --box-width 3

# Flat picture: a checkerboard with no depth at relief 0 and 5 %, then with
# the depth ZipDepth gives the desktop screenshot (its bowl) at 5 %, then the
# same with Flatten at 100 %
"$PY" "$HERE/make_checker.py" "$R/checker.png"
"$PY" "$T" "$R/checker.png" flat "$R/pics" checker_flat_r0 --relief 0 --box 0.6
"$PY" "$T" "$R/checker.png" flat "$R/pics" checker_flat_r5 --relief 0.05 --box 0.6
"$PY" "$T" "$R/checker.png" "$R/jit/desktop_raw.f32" "$R/pics" checker_desktopdepth_r10 \
  --dw 512 --dh 288 --relief 0.1 --box 0.6 --cut 0
"$PY" "$T" "$R/checker.png" "$R/jit/desktop_raw.f32" "$R/pics" checker_desktopdepth_r10_flatten \
  --dw 512 --dh 288 --relief 0.1 --box 0.6 --cut 0 --flatten 1
