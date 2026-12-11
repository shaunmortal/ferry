#!/usr/bin/env python3
"""One application, both systems: three drivers share one bus (an IIO humidity sensor, an hwmon
temperature sensor and an IIO light sensor), every chip gets the same state on Linux and on QNX
(random, with the registers the drivers read set to room conditions),
and tools/ferry-sensors.c, built for each, prints every reading in SI units. The two printouts
are compared line for line and saved to results/sensors-demo.json. On QNX each driver runs in its
own restricted secpol type (ferry/secpol/enforce.sh first), and the policy's refusals during the run
are saved with it.

    python3 ferry/tools/sensors_demo.py [seed]
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import DRIVERS, LINUX_BUILD, QNX_DIR, RESULTS, make_states, run, to_qnx, unload_others, write_states  # noqa: E402
from secpol_gen import secpol_type  # noqa: E402

NAMES = ["si7020", "tmp102", "bh1750"]           # bound in this order: iio:device0, hwmon0, iio:device1
# on top of the random state, the registers each driver reads set to room conditions, so the
# printout reads like a room: {driver: {state offset: byte}}
ROOM = {
    "si7020": {0xe3: 0x67, 0xe4: 0x8c,            # temperature, command 0xE3: 24.2 C
               0xe5: 0x68, 0xe6: 0x73},           # humidity, command 0xE5: 45 %RH
    "tmp102": {0: 0x0b, 1: 0xc0,                  # temperature register: 23.5 C in the 13-bit
               2: 0x60, 3: 0xa0},                 # format probe selects (EM); configuration
    "bh1750": {0x20: 0x01, 0x21: 0x68},           # one-time H-resolution result: 360 counts, 300 lux
}
LINUX = ["colima", "ssh", "--", "sudo", "sh"]
QNX = [str(RESULTS.parent.parent / "env/qnx-ssh.sh"), "sh"]
OUT = RESULTS.parent / "sensors-demo.json"
REFUSALS = "/dev/secpolgenerate/errors"
MARK = "--- refused"


def states(seed):
    """{address: image}: one state for each driver's chip"""
    merged = {}
    for name in NAMES:
        drv = DRIVERS[name]
        assert drv["addr"] not in merged, f"{name}: two chips at 0x{drv['addr']:02x}"
        img = bytearray(make_states(drv, 1, seed)[drv["addr"]][0])
        for off, byte in ROOM[name].items():
            img[off] = byte
        merged[drv["addr"]] = [bytes(img)]
    return merged


def chip_list():
    return ",".join(f"0x{DRIVERS[n]['addr']:02x}:{DRIVERS[n]['mode']}" for n in NAMES)


def load(d, states_dir):
    return "\n".join(f"dd if={states_dir}/states-{DRIVERS[n]['addr']:02x}.bin of={d}/chip-0x{DRIVERS[n]['addr']:02x} "
                     f"bs=512 count=1 2>/dev/null" for n in NAMES)


def linux_script(states_dir):
    files = sorted({DRIVERS[n]["file"] for n in NAMES})
    bind = "\n".join(f"""{unload_others(n, DRIVERS[n])}
echo {n} 0x{DRIVERS[n]['addr']:02x} > /sys/bus/i2c/devices/i2c-$B/new_device""" for n in NAMES)
    unbind = "\n".join(f"echo 0x{DRIVERS[n]['addr']:02x} > /sys/bus/i2c/devices/i2c-$B/delete_device" for n in NAMES)
    return f"""set -u
rmmod ferry_i2c {' '.join(files)} 2>/dev/null
insmod {LINUX_BUILD}/ferry_i2c.ko chips={chip_list()} || exit 1
for f in {' '.join(files)}; do
  for m in $(modinfo -F depends {LINUX_BUILD}/drivers/$f.ko | tr , ' '); do modprobe $m || exit 1; done
  insmod {LINUX_BUILD}/drivers/$f.ko || exit 1
done
D=/sys/kernel/debug/ferry
B=$(cat $D/bus)
{load("$D", states_dir)}
{bind}
sleep 1
{LINUX_BUILD}/ferry-sensors
{unbind}
rmmod ferry_i2c
true"""


def qnx_script():
    start = "\n".join(f"""on -T {secpol_type(n)} {QNX_DIR}/ferry-{DRIVERS[n]['file']} -b /dev/i2c9 -a 0x{DRIVERS[n]['addr']:02x} -n {n} -o {QNX_DIR}/probe-{n} 2>/dev/null &
waitfor {QNX_DIR}/probe-{n} 30 >/dev/null""" for n in NAMES)
    return f"""export LD_LIBRARY_PATH={QNX_DIR}
slay -f i2c-ferry {' '.join('ferry-' + DRIVERS[n]['file'] for n in NAMES)} >/dev/null 2>&1
rm -f {' '.join(f'{QNX_DIR}/probe-{n}' for n in NAMES)}
sleep 1
{QNX_DIR}/i2c-ferry -c {chip_list()} </dev/null >/dev/null 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
{load("/dev/ferry", QNX_DIR)}
N=$(grep -c "type:ferry_" {REFUSALS})
{start}
sleep 1
{QNX_DIR}/ferry-sensors
slay -f i2c-ferry {' '.join('ferry-' + DRIVERS[n]['file'] for n in NAMES)} >/dev/null 2>&1
echo "{MARK}"
grep "type:ferry_" {REFUSALS} | tail -n +$((N + 1))
true"""


def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    out_dir = LINUX_BUILD / "sensors-demo"
    paths = write_states(states(seed), out_dir)
    to_qnx(paths)
    linux = run(LINUX, linux_script(out_dir))
    qnx, refused = run(QNX, qnx_script()).split(MARK + "\n")
    same = linux == qnx
    types = {n: secpol_type(n) for n in NAMES}
    OUT.write_text(json.dumps(dict(seed=seed, drivers=NAMES, types=types, linux=linux, qnx=qnx, same=same,
                                   refused=refused.splitlines()), indent=1))
    print("--- Linux\n" + linux + "--- QNX, each driver in its own type\n" + qnx + MARK + "\n" + (refused or "(none)\n"))
    print("the same on both sides" if same else "DIFFERENT")
    return 0 if same and not refused else 1


if __name__ == "__main__":
    sys.exit(main())
