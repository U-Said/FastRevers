#!/bin/sh
# Makes FastRevers-Linux-<arch>.tar.gz from build/linux/glibc and build/linux/musl (made by linux/build.sh).
#   sh linux/package.sh x64|arm64 [OUTDIR]
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
ARCH=$1
OUT=${2:-$ROOT/build}
NAME=FastRevers-Linux-$ARCH
STAGE=$ROOT/build/stage/$NAME
VER=$(sed -n 's/^#define LS_VERSION "\(.*\)"/\1/p' "$ROOT/core/ls_core.h")
rm -rf "$STAGE"
mkdir -p "$STAGE/icons" "$STAGE/openrc" "$STAGE/runit" "$STAGE/bin"
for libc in glibc musl; do
    [ -x "$ROOT/build/linux/$libc/fastreversd" ] || continue
    mkdir -p "$STAGE/bin/$libc"
    cp "$ROOT/build/linux/$libc/fastreversd" "$ROOT/build/linux/$libc/fastrevers" "$STAGE/bin/$libc/"
done
[ -d "$STAGE/bin/glibc" ] || { echo "no glibc build"; exit 1; }
cp "$ROOT/linux/install.sh" "$ROOT/linux/uninstall.sh" "$ROOT/linux/fastrevers-update" \
   "$ROOT/linux/fastrevers.service" "$ROOT/linux/fastrevers.desktop" "$ROOT/LICENSE" "$STAGE/"
cp "$ROOT/linux/README.txt" "$STAGE/README.txt"
cp "$ROOT/linux/openrc/fastrevers" "$STAGE/openrc/"
cp "$ROOT/linux/runit/run" "$STAGE/runit/"
for s in 16 32 48 128; do cp "$ROOT/extension/icons/fr-$s.png" "$STAGE/icons/"; done
cp "$ROOT/art/fr-24.png" "$STAGE/icons/"
printf '%s\n' "$VER" > "$STAGE/VERSION"
printf '%s\n' "$ARCH" > "$STAGE/ARCH"
find "$STAGE" -type d -exec chmod 755 {} +
chmod 755 "$STAGE"/*.sh "$STAGE/fastrevers-update" "$STAGE/runit/run" "$STAGE/openrc/fastrevers" "$STAGE"/bin/*/*
chmod 644 "$STAGE/fastrevers.service" "$STAGE/fastrevers.desktop" "$STAGE/LICENSE" "$STAGE/README.txt" \
          "$STAGE/VERSION" "$STAGE/ARCH" "$STAGE"/icons/*
mkdir -p "$OUT"
tar -C "$ROOT/build/stage" --owner=0 --group=0 --numeric-owner --sort=name -czf "$OUT/$NAME.tar.gz" "$NAME"
tar -tzvf "$OUT/$NAME.tar.gz"
echo "$OUT/$NAME.tar.gz"
