#!/bin/sh
# Draws the in world keyboard's sheets to PNG with the desktop JDK, through the
# app's own layout and art code. Needs the generated XrShared, so run
# ./gradlew :app:generateXrShared once first.
#
#     tools/kbpreview/preview.sh [out-dir]
set -e
root=$(cd "$(dirname "$0")/../.." && (pwd -W 2>/dev/null || pwd))
out=${1:-$root/build/kbpreview}
classes=$root/build/kbpreview-classes
mkdir -p "$classes"
javac -d "$classes" \
    "$root/app/build/generated/source/xrshared/com/limelight/binding/video/XrShared.java" \
    "$root/app/src/main/java/com/limelight/binding/input/VrKeyLayout.java" \
    "$root/app/src/main/java/com/limelight/binding/video/XrKeyboardArt.java" \
    "$root/tools/kbpreview/KeyboardPreview.java"
java -Djava.awt.headless=true -cp "$classes" KeyboardPreview "$out"
