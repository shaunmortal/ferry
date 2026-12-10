#!/bin/bash
# Stripped copies of Ferry's QNX programs for the target, whose disk is small; build/ keeps the
# debug info for gdb and the dumps.
set -euo pipefail
cd "$(dirname "$0")"
rm -rf build-target && mkdir -p build-target
for f in qnx/build/aarch64le/* shim/build/aarch64le/ferry-*; do
    [ -f "$f" ] && ntoaarch64-strip -o "build-target/$(basename "$f")" "$f"
done
# the drivers' UBSAN runtime, which the target image does not carry (LD_LIBRARY_PATH=/tmp/ferry)
for l in libubsan.so.1 libstdc++.so.6; do
    ntoaarch64-strip -o "build-target/$l" "$QNX_TARGET/aarch64le/lib/$l"
done
# QNX's System Launch and Monitor, which the target image does not carry either
ntoaarch64-strip -o build-target/slm "$QNX_TARGET/aarch64le/usr/sbin/slm"
ntoaarch64-strip -o build-target/slmctl "$QNX_TARGET/aarch64le/bin/slmctl"
ntoaarch64-strip -o build-target/libexpat.so.2 "$QNX_TARGET/aarch64le/usr/lib/libexpat.so.2"
