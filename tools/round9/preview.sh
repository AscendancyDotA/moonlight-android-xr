#!/bin/sh
# Round 9: the Diorama tab's Steady, Range and Presets pages and the hover
# help as PNGs, through the app's own XrPageArt with the desktop JDK and the
# C tuneLive for which rows are greyed. Needs the generated XrShared
# (./gradlew :app:generateXrShared) and zig.
#
#     tools/round9/preview.sh [out-dir]
set -e
root=$(cd "$(dirname "$0")/../.." && (pwd -W 2>/dev/null || pwd))
out=${1:-$root/build/round9preview}
classes=$root/build/round9preview-classes
src=$root/app/src/main/java/com/limelight/binding/video
jni=$root/app/src/main/jni/xr-renderer
mkdir -p "$classes"
TMP="$classes" TEMP="$classes" ZIG_GLOBAL_CACHE_DIR="${ZIG_GLOBAL_CACHE_DIR:-$root/build/zigcache}" zig cc -O1 -I"$jni" -I"$root/app/src/test/cpp/stubs" -o "$classes/live.exe" "$root/tools/round9/live.c" "$jni/xr_tune.c"
masks=$("$classes/live.exe")
javac -encoding UTF-8 -d "$classes" \
    "$root/app/build/generated/source/xrshared/com/limelight/binding/video/XrShared.java" \
    "$src/XrKeyboardArt.java" "$root/app/src/main/java/com/limelight/binding/input/VrKeyLayout.java" \
    "$src/XrPageArt.java" "$src/Tune.java" "$src/TunePresets.java" "$src/Diorama.java" \
    "$src/DepthRates.java" "$src/HoleFill.java" "$root/tools/round9/PanelPreview.java"
java -Djava.awt.headless=true -cp "$classes" com.limelight.binding.video.PanelPreview "$out" "$root/app/src/main/res" $masks
