#!/bin/bash
# Round 14 lab: the still clips and the moving clips with and without the
# gauge step, as the defaults have them, with every filter off, with the
# range's time constant at 0 as well, and as a relief.
#
# Build (zig, from the repo's root):
#   S=app/src/main/jni/xr-renderer
#   zig cc -O2 -I $S -I app/src/test/cpp/stubs tools/round14/pulse14.c $S/xr_depthmap.c \
#       $S/xr_steady.c $S/xr_depthrange.c $S/xr_diorama.c $S/xr_tune.c -o pulse14.exe
#
#   tools/round14/lab.sh <pulse14.exe> [still dir] [clip dir]
X=$1
D=${2:-E:/dev/iw3lab-data/round11/still384}
C=${3:-E:/dev/iw3lab-data/round11/clips384}
for N in room landscape desktop; do
  for G in 0 100; do
    echo "== $N still, gauge $G: defaults | filters off | filters off + range 0 | relief, filters off"
    $X $D $N --gauge $G
    $X $D $N --gauge $G --filters-off
    $X $D $N --gauge $G --filters-off --range-tau 0
    $X $D $N --gauge $G --filters-off --relief
  done
done
for N in move pan step still; do
  for G in 0 100; do
    echo "== $N clip, gauge $G: defaults | filters off"
    $X $C $N --clip --gauge $G
    $X $C $N --clip --gauge $G --filters-off
  done
done
echo "== identical frame, gauge 100, filters off"
$X $D room --identical --gauge 100 --filters-off
