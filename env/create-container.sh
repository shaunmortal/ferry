#!/bin/bash
# Build the image and (re)create the "qnx-build" container. Run on the Mac.
# Mounts: the SDP (~/qnx800), the QNX licence dir (~/.qnx),
# QNX Software Center for Linux (~/qnx-qsc), and this repo (~/parole).
set -euo pipefail
cd "$(dirname "$0")"
REPO="$(cd .. && pwd)"
mkdir -p "$HOME/.qnx" "$HOME/qnx800" "$HOME/qnx-qsc/installer"
docker build --platform linux/amd64 -t qnx800-c \
    --build-arg USER_NAME="$(id -un)" --build-arg USER_ID="$(id -u)" --build-arg GROUP_ID="$(id -g)" .
docker rm -f qnx-build >/dev/null 2>&1 || true
docker create -it --name qnx-build --platform linux/amd64 \
    -v "$HOME/qnx800:/home/$(id -un)/qnx800" \
    -v "$HOME/.qnx:/home/$(id -un)/.qnx" \
    -v "$HOME/qnx-qsc:/home/$(id -un)/qnx-qsc" \
    -v "$REPO:/home/$(id -un)/parole" \
    qnx800-c
docker start qnx-build
echo "qnx-build is running."
