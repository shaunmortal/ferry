#!/bin/bash
# Build ferry/rpi4/ifs-ferry-rpi4.bin inside qnx-build:  env/run.sh ferry/rpi4/build.sh
# Needs QNX's RPi4 BSP (env/qsc-rpi4.sh installs it) and Ferry's built drivers (ferry/deploy.sh
# or env/run.sh ferry/shim/build.sh + ferry/strip.sh fill ferry/build-target).
set -euo pipefail
cd "$(dirname "$0")"
export HERE="$PWD" FERRY="$PWD/../build-target"
BSP="$PWD/../../env/out/rpi4/bsp"
ZIP=$(ls "$HOME"/qnx800/bsp/BSP_raspberrypi-bcm2711-rpi4_*.zip | tail -1)
if [ ! -d "$BSP/prebuilt" ]; then
    mkdir -p "$BSP" && python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$ZIP" "$BSP"
fi
# zipfile drops the mode bits, and mkifs copies them: put the zip's modes back.
python3 - "$ZIP" "$BSP" <<'PY'
import os, sys, zipfile
for i in zipfile.ZipFile(sys.argv[1]).infolist():
    mode = (i.external_attr >> 16) & 0o777
    path = os.path.join(sys.argv[2], i.filename)
    if mode and not i.is_dir() and os.path.isfile(path):
        os.chmod(path, mode)
PY
OUT="$PWD/../../env/out/rpi4"
# QNX's I2C driver, rebuilt from the BSP's source with i2c-bcm2711-qemu.patch (see README.md).
I2C="$BSP/src/hardware/i2c/bcm2711-qemu"        # beside the original: its Makefiles use ../common.mk
rm -rf "$I2C" && cp -r "$BSP/src/hardware/i2c/bcm2711" "$I2C"
patch -s -d "$I2C" -p1 < i2c-bcm2711-qemu.patch
make -s -C "$I2C" clean >/dev/null     # the copy may hold objects older than the patch
make -s -C "$I2C" EXTRA_INCVPATH="$BSP/src/hardware/startup/boards/public" >/dev/null
export I2C_BIN="$I2C/aarch64/le/i2c-bcm2711-qemu"    # the make names it after its directory
mkifs -r "$BSP/install" -r "$BSP/prebuilt" ferry-rpi4.build "$OUT/ifs-ferry-rpi4.bin"
ls -la "$OUT/ifs-ferry-rpi4.bin"
