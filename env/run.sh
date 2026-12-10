#!/bin/bash
# Run a repo script inside qnx-build, from the Mac:  env/run.sh env/build-image.sh
# Paths are relative to the repo root. The SDP environment is sourced first.
set -euo pipefail
[ $# -ge 1 ] || { echo "usage: $0 <repo-relative script> [args...]" >&2; exit 1; }
TTY=(-i); [ -t 0 ] && [ -t 1 ] && TTY=(-it)
exec docker exec "${TTY[@]}" qnx-build bash -c \
    'source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null 2>&1 || true; cd "$HOME/parole" && script=$1 && shift && exec bash "$script" "$@"' \
    _ "$@"
