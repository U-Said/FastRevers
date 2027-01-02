#!/bin/bash
# Builds build/macos/FastRevers.app — one universal binary for Apple Silicon and Intel, macOS 11+.
# Needs only the Xcode command line tools:  xcode-select --install
set -euo pipefail
cd "$(dirname "$0")/.."

OUT=build/macos
APP=$OUT/FastRevers.app
FLAGS=(-O2 -Wall -Wextra -Wno-unused-parameter -arch arm64 -arch x86_64 -mmacosx-version-min=11.0)

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"

clang -std=c11 "${FLAGS[@]}" -c core/ls_core.c -o "$OUT/ls_core.o"
clang -std=c11 "${FLAGS[@]}" -c core/fr_ui.c -o "$OUT/fr_ui.o"
clang -std=c11 "${FLAGS[@]}" -c core/fr_verify.c -o "$OUT/fr_verify.o"
clang -fobjc-arc "${FLAGS[@]}" -Icore macos/main.m "$OUT/ls_core.o" "$OUT/fr_ui.o" "$OUT/fr_verify.o" \
  -framework Cocoa -framework Carbon -framework ApplicationServices \
  -o "$APP/Contents/MacOS/FastRevers"
clang -std=c11 "${FLAGS[@]}" core/coretest.c core/ls_core.c core/fr_ui.c core/fr_verify.c -o "$OUT/coretest"

cp macos/Info.plist "$APP/Contents/Info.plist"
printf 'APPL????' > "$APP/Contents/PkgInfo"
iconutil -c icns macos/LS.iconset -o "$APP/Contents/Resources/LS.icns"

# Ad-hoc signature: Apple Silicon runs only signed code. Without a paid Apple ID the app is not notarized,
# so the first launch needs "Open Anyway" (see README).
codesign --force --sign - "$APP"
codesign --verify --verbose=1 "$APP"
lipo -info "$APP/Contents/MacOS/FastRevers"
echo "Built $APP"
