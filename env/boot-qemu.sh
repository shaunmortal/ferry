#!/bin/bash
# Boot the aarch64le QNX 8.0 image natively on the Mac with QEMU (TCG).
# QEMU 11 dropped virt-4.2, so use virt-7.2 + cortex-a57; hvf does not boot this image.
# User networking: ssh on 127.0.0.1:2222. Serial console: env/out/vm/serial.log
set -euo pipefail
VM="$(cd "$(dirname "$0")" && pwd)/out/vm"
cd "$VM"
[ -f output/qemu.pid ] && kill "$(cat output/qemu.pid)" 2>/dev/null && sleep 1
rm -f serial.log
qemu-system-aarch64 -machine virt-7.2 -cpu cortex-a57 -accel tcg -smp 2 -m 1G \
    -drive file=output/disk-qemu,format=raw,if=none,id=drv0 -device virtio-blk-device,drive=drv0 \
    -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 -device virtio-net-device,netdev=net0 \
    -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-device,rng=rng0 \
    -kernel output/ifs.bin -display none -serial file:serial.log -monitor none \
    -pidfile output/qemu.pid -daemonize
for _ in $(seq 1 120); do grep -q "Startup complete" serial.log 2>/dev/null && break; sleep 1; done
grep -q "Startup complete" serial.log || { echo "QNX did not boot in 120 s; see $VM/serial.log" >&2; exit 1; }
echo "QNX booted (pid $(cat output/qemu.pid)). Try: env/qnx-ssh.sh uname -a"
