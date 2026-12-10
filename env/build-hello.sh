#!/bin/bash
# Prove qcc works end to end. Run via:  env/run.sh env/build-hello.sh
set -euo pipefail
cd "$(dirname "$0")"; mkdir -p out
qcc -Vgcc_ntoaarch64le -Wall -O2 -o out/hello hello.c
file out/hello
