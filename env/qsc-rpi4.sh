#!/bin/bash
# Install QNX's Raspberry Pi 4 BSP into the SDP inside qnx-build. YOU run this in a
# terminal (it asks for your myQNX login):   cd ~/qnx && env/run.sh env/qsc-rpi4.sh
# About 23 MB from QNX's server (BSP 0.4.0.837 + any missing dependencies).
# Your password is read hidden and never written to the log.
set -uo pipefail
LOG="$HOME/qnx-qsc/qsc-rpi4.log"
CLT="$HOME/qnx-qsc/qnxsoftwarecenter/qnxsoftwarecenter_clt"
read -r -p "myQNX username (email): " QUSER
read -r -s -p "myQNX password: " QPASS; echo
"$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" -destination "$HOME/qnx800" \
    -installPackage com.qnx.qnx800.bsp.hw.raspberrypi_bcm2711_rpi4 2>&1 \
    | sed -E 's/[A-Z0-9]{4}(-[A-Z0-9]{4}){4,}/<key-hidden>/g' | tee "$LOG"
echo "[exit ${PIPESTATUS[0]}]" | tee -a "$LOG"
unset QPASS
echo "Done. Tell Claude: the log is ~/qnx-qsc/qsc-rpi4.log"
