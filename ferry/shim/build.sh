#!/bin/bash
# Build the shim and drivers inside qnx-build:  env/run.sh ferry/shim/build.sh [make args]
set -euo pipefail
make -C "$(dirname "$0")" "$@"
