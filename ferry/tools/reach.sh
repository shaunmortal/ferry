#!/bin/bash
# Compile and link each listed Linux driver, unmodified, against the shim (inside qnx-build):
#   env/run.sh ferry/tools/reach.sh ferry/reach/drivers.txt
# Each line of the list: <module name> <source path, repo-relative>. Writes ferry/reach/build/<name>.{o,err,lerr}
# and the program ferry/reach/build/ferry-<name> when it links. Uses the shim objects and the Linux libraries
# (libferry-linux.a: hwmon-vid, the PMBus core) of the last shim build.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SHIM="$ROOT/ferry/shim"
OUT="$ROOT/ferry/reach/build"
CFLAGS="$(make -s -C "$SHIM" -f Makefile -f - print-cflags <<'EOF'
print-cflags: ; @echo $(CFLAGS)
EOF
)"
export ROOT SHIM OUT CFLAGS
mkdir -p "$OUT"
one() {
    local name=$1 src=$ROOT/$2
    cd "$SHIM" || return
    qcc -Vgcc_ntoaarch64le $CFLAGS -I"$(dirname "$src")" -DKBUILD_MODNAME="\"$name\"" \
        -c -o "$OUT/$name.o" "$src" 2> "$OUT/$name.err" || return 0
    qcc -Vgcc_ntoaarch64le -o "$OUT/ferry-$name" "$OUT/$name.o" build/aarch64le/shim/*.o build/aarch64le/libferry-linux.a -lubsan 2> "$OUT/$name.lerr" || true
}
export -f one
xargs -P 4 -L 1 bash -c 'one "$0" "$1"' < "$ROOT/$1"
