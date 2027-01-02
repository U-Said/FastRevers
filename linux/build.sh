#!/bin/sh
# Builds the Linux programs into OUT (default build/linux/<libc>): the service fastreversd, the session helper
# fastrevers and the test test_daemon. Needs only a C compiler and the C library headers: libxkbcommon, libsystemd
# (or libelogind), libX11 and libcairo are loaded at run time when present.
#   sh linux/build.sh [OUT]
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if ldd --version 2>&1 | grep -qi musl; then LIBC=musl; else LIBC=glibc; fi
OUT=${1:-$ROOT/build/linux/$LIBC}
mkdir -p "$OUT"
CC=${CC:-cc}
CFLAGS="-std=gnu11 -O2 -Wall -Wextra -Wno-format-truncation -Wno-unknown-warning-option -Wno-maybe-uninitialized
 -fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIE -I$ROOT/core -I$ROOT/linux"
LDFLAGS="-pie -Wl,-z,relro,-z,now -Wl,--as-needed"
# shellcheck disable=SC2086
$CC $CFLAGS -o "$OUT/fastreversd" "$ROOT/linux/daemon.c" "$ROOT/core/ls_core.c" "$ROOT/core/fr_verify.c" $LDFLAGS -ldl
# shellcheck disable=SC2086
$CC $CFLAGS -o "$OUT/fastrevers" "$ROOT/linux/agent.c" "$ROOT/core/ls_core.c" "$ROOT/core/fr_ui.c" $LDFLAGS -ldl
# shellcheck disable=SC2086
$CC $CFLAGS -o "$OUT/test_daemon" "$ROOT/linux/test_daemon.c" $LDFLAGS
strip "$OUT/fastreversd" "$OUT/fastrevers"
"$OUT/fastreversd" --version
echo "built ($LIBC): $OUT"
