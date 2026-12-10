#!/bin/bash
# Install QNX Software Center (Linux) and SDP 8.0 inside qnx-build. YOU run this
# yourself in a terminal (it is interactive):   env/run.sh env/qsc-setup.sh
# Put the Linux installer (qnx-setup-*-linux.run) in ~/qnx-qsc/installer/ first.
# The installer shows QNX's licence: read it and accept it yourself.
# Your myQNX password is read hidden and never written to the log.
set -uo pipefail
LOG="$HOME/qnx-qsc/qsc-setup.log"
CLT="$HOME/qnx-qsc/qnxsoftwarecenter/qnxsoftwarecenter_clt"
: > "$LOG"
if [ ! -x "$CLT" ]; then
    ls "$HOME"/qnx-qsc/installer/qnx-setup-*-linux.run >/dev/null 2>&1 \
        || { echo "Put qnx-setup-*-linux.run in ~/qnx-qsc/installer/ on the Mac first."; exit 1; }
    sh "$HOME"/qnx-qsc/installer/qnx-setup-*-linux.run --nox11 -- -t "$HOME/qnx-qsc" -d \
        || { echo "QSC install failed" | tee -a "$LOG"; exit 1; }
fi
read -r -p "myQNX username (email): " QUSER
read -r -s -p "myQNX password: " QPASS; echo
run() {
    echo "+ qnxsoftwarecenter_clt $*" | tee -a "$LOG"
    "$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" "$@" 2>&1 \
        | sed -E 's/[A-Z0-9]{4}(-[A-Z0-9]{4}){4,}/<key-hidden>/g' | tee -a "$LOG"
    echo "[exit ${PIPESTATUS[0]}]" | tee -a "$LOG"
}
run -version
run -syncLicenseKeys
run -listLicenseKeys
if [ -z "$(ls -A "$HOME/.qnx/license" 2>/dev/null)" ]; then
    # Sync can lag behind a fresh deploy: add the key by hand (myQNX > License Manager > click the serial number).
    read -r -s -p "Sync found no key. Paste your licence key (hidden): " QKEY; echo
    [ -n "$QKEY" ] || { echo "STOP: no key given." | tee -a "$LOG"; exit 2; }
    echo "+ qnxsoftwarecenter_clt -addLicenseKey <hidden>" | tee -a "$LOG"
    "$CLT" -myqnx.user "$QUSER" -myqnx.password "$QPASS" -addLicenseKey "$QKEY" 2>&1 | sed "s/$QKEY/<hidden>/g" | tee -a "$LOG"
    unset QKEY
    run -listLicenseKeys
    [ -n "$(ls -A "$HOME/.qnx/license" 2>/dev/null)" ] \
        || { echo "STOP: key not accepted. Check it in myQNX > License Manager and rerun." | tee -a "$LOG"; exit 2; }
fi
run -activateAll
run -mirror
run -installBaseline com.qnx.qnx800 -destination "$HOME/qnx800"
run -destination "$HOME/qnx800" -installPackage \
    com.qnx.qnx800.target.qemuvirt,com.qnx.qnx800.target.driver.virtio,com.qnx.qnx800.target.net.devsvirtio,com.qnx.qnx800.host.mkqnximage,com.qnx.qnx800.target.bsp.i2c
run -listInstalledRoots
echo "Done. Log on the Mac: ~/qnx-qsc/qsc-setup.log"
