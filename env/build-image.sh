#!/bin/bash
# Build the aarch64le QNX 8.0 QEMU image. Run via:  env/run.sh env/build-image.sh
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null
mkdir -p "$HERE/out/vm"
[ -f "$HERE/out/qnxvm_key.pub" ] || ssh-keygen -q -t ed25519 -N '' -C qnx-vm -f "$HERE/out/qnxvm_key"
cd "$HERE/out/vm"
LC_ALL=C mkqnximage --clean --type=qemu --arch=aarch64le --hostname=parole \
    --ssh-ident="$HERE/out/qnxvm_key.pub" --secpol=open --policy="$HERE/parole-secpol.txt" --noprompt
ls -la output/ifs.bin output/disk-qemu*
