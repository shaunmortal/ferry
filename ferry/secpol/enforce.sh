#!/bin/bash
# Enforce Ferry's driver types on the QEMU target (an image built by env/build-image.sh, whose
# secpolgenerate runs in open mode: every type is unrestricted unless its config says otherwise).
# Compiles the image's policy together with ferry-drivers.secpol and ferry-judge.secpol (secpol_gen.py), installs it where an open-mode
# image loads it (/data/var/secpol/secpol.bin; the one it replaces is kept once, as
# secpol.bin.before-ferry), marks every ferry_*_t type restricted, and reboots the target.
#   ferry/secpol/enforce.sh            then: python3 ferry/tools/secpol_demo.py
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
D=/data/var/secpol
cat "$ROOT/env/parole-secpol.txt" "$ROOT"/ferry/secpol/ferry-{drivers,judge}.secpol > "$ROOT/env/out/qnx-secpol.txt"
docker exec qnx-build bash -c 'source "$HOME/qnx800/qnxsdp-env.sh" >/dev/null 2>&1; cd "$HOME/parole" &&
    secpolcompile -o env/out/qnx-secpol.bin env/out/qnx-secpol.txt'
"$ROOT/env/qnx-ssh.sh" --put "$ROOT/env/out/qnx-secpol.bin"
TYPES=$(sed -n 's/^type \(ferry_[a-z0-9_]*_t\);.*/\1/p' "$ROOT"/ferry/secpol/ferry-{drivers,judge}.secpol | tr '\n' ' ')
"$ROOT/env/qnx-ssh.sh" "[ -e $D/secpol.bin.before-ferry ] || cp $D/secpol.bin $D/secpol.bin.before-ferry
cp /tmp/qnx-secpol.bin $D/secpol.bin
for t in $TYPES; do grep -qx \"type \$t restricted\" $D/config || echo \"type \$t restricted\" >> $D/config; done
sync"
"$ROOT/env/boot-qemu.sh"      # secpolgenerate reads its config and the policy at boot
echo "restricted: $TYPES"
