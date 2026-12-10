#!/bin/bash
# Build drivers against shim-mutant, the shim with one planted bug (tools/bench.py mutants), and
# strip them for the target:  env/run.sh ferry/tools/mutant-build.sh ferry-tmp102 ferry-lm75 ...
set -euo pipefail
cd "$(dirname "$0")/../shim-mutant"
# a fresh copy made on the Mac can reach the container a moment late (seen once as "No rule to
# make target"): one more try
make -j8 "${@/#/build/aarch64le/}" >/dev/null 2>&1 || make -j8 "${@/#/build/aarch64le/}" >/dev/null
mkdir -p target
for t in "$@"; do ntoaarch64-strip -o "target/$t" "build/aarch64le/$t"; done
