#!/bin/bash
# Build Ferry's QNX programs inside qnx-build:  env/run.sh ferry/qnx/build.sh [make args]
set -euo pipefail
make -C "$(dirname "$0")" "$@"
