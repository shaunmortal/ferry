#!/usr/bin/env python3
"""Ferry's judge: run a Linux driver on Linux and on QNX against the same chip states, and compare.

    tools/judge.py si7020 tmp102 [-n 200] [--seed 1]

For each driver, N random chip states (with the registers in DRIVERS pinned) are loaded in turn
into the simulated chip on both sides. Each time the driver is bound fresh, every file it
publishes is read with ferry-cat, and the bus log is taken. A state passes when the files, their
contents and errors, and every byte on the bus are the same on both. Results go to
results/judge/<driver>.json.

Linux runs in the Colima VM (ferry/linux/ferry_i2c.ko); QNX in the QEMU VM (ferry/deploy.sh).
"""
import argparse
import json
import re
import random
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

FERRY = Path(__file__).resolve().parent.parent
REPO = FERRY.parent
LINUX_BUILD = FERRY / "linux" / "build"
RESULTS = REPO / "results" / "judge"
QNX_DIR = "/tmp/ferry"

# name: the i2c id; file: the driver source (ferry-<file> on QNX, <file>.ko on Linux);
# mode: the chip's register model; pins: {state offset: (keep mask, set bits)}, the bits a probe
# checks (chip IDs, fixed config bits), so random states reach the rest of the driver;
# settle_ms: wait after binding.
DRIVERS = {
    "si7020": dict(file="si7020", addr=0x40, mode="byte", pins={}, settle_ms=0),
    # config (word 1): R0 and R1 set, the low nibble clear, or probe says -ENODEV
    "tmp102": dict(file="tmp102", addr=0x48, mode="word", pins={2: (0xff, 0x60), 3: (0xf0, 0x00)}, settle_ms=50),
    "tmp108": dict(file="tmp108", addr=0x48, mode="word", pins={}, settle_ms=0),
    "lm75": dict(file="lm75", addr=0x48, mode="word", pins={}, settle_ms=0),
    "lm73": dict(file="lm73", addr=0x48, mode="word", pins={}, settle_ms=0),
    "jc42": dict(file="jc42", addr=0x18, mode="word", pins={}, settle_ms=0),
    "ina219": dict(file="ina2xx", addr=0x40, mode="word", pins={}, settle_ms=0),
    "aht10": dict(file="aht10", addr=0x38, mode="byte", pins={}, settle_ms=0),
    "sht4x": dict(file="sht4x", addr=0x44, mode="byte", pins={}, settle_ms=0),
    "hdc1000": dict(file="hdc100x", addr=0x40, mode="byte", pins={}, settle_ms=0),
    "bh1750": dict(file="bh1750", addr=0x23, mode="byte", pins={}, settle_ms=0),
    "bh1780": dict(file="bh1780", addr=0x29, mode="byte", pins={}, settle_ms=0),
    # DEVICE_ID (0x00) must read 0x7d
    "isl29125": dict(file="isl29125", addr=0x44, mode="byte", pins={0x00: (0x00, 0x7d)}, settle_ms=0),
    "max44009": dict(file="max44009", addr=0x4a, mode="byte", pins={}, settle_ms=0),
    "opt3001": dict(file="opt3001", addr=0x44, mode="word", pins={}, settle_ms=0),
    "tsl2561": dict(file="tsl2563", addr=0x39, mode="byte", pins={}, settle_ms=0),
    # the chip answers at 0x38 (command, data MSB) and at 0x39 (data LSB)
    "veml6070": dict(file="veml6070", addr=0x38, mode="byte", pins={}, settle_ms=0, more=[(0x39, "byte")]),
    # WHO_AM_I (0x07) must read 0xc4
    "mag3110": dict(file="mag3110", addr=0x0e, mode="byte", pins={0x07: (0x00, 0xc4)}, settle_ms=0),
    # WHO_AM_I (0x0c) must read 0xc4
    "mpl3115": dict(file="mpl3115", addr=0x60, mode="byte", pins={0x0c: (0x00, 0xc4)}, settle_ms=0),
    "dps310": dict(file="dps310", addr=0x77, mode="byte", pins={}, settle_ms=0),
    # --- hwmon ---
    "adc128d818": dict(file="adc128d818", addr=0x1d, mode="byte", pins={}, settle_ms=0),
    "adm1021": dict(file="adm1021", addr=0x18, mode="byte", pins={}, settle_ms=0),
    "ads7828": dict(file="ads7828", addr=0x48, mode="byte", pins={}, settle_ms=0),
    "ds1621": dict(file="ds1621", addr=0x48, mode="word", pins={}, settle_ms=0),
    "ds620": dict(file="ds620", addr=0x48, mode="word", pins={}, settle_ms=0),
    "emc1402": dict(file="emc1403", addr=0x18, mode="byte", pins={}, settle_ms=0),
    "hih6130": dict(file="hih6130", addr=0x27, mode="byte", pins={}, settle_ms=0),
    "ina238": dict(file="ina238", addr=0x40, mode="word", pins={}, settle_ms=0),
    "lm63": dict(file="lm63", addr=0x4c, mode="byte", pins={}, settle_ms=0),
    "lm77": dict(file="lm77", addr=0x48, mode="word", pins={}, settle_ms=0),
    "lm80": dict(file="lm80", addr=0x28, mode="byte", pins={}, settle_ms=0),
    "lm83": dict(file="lm83", addr=0x18, mode="byte", pins={}, settle_ms=0),
    "lm92": dict(file="lm92", addr=0x48, mode="word", pins={}, settle_ms=0),
    "lm95231": dict(file="lm95241", addr=0x19, mode="byte", pins={}, settle_ms=0),
    "lm95235": dict(file="lm95245", addr=0x18, mode="byte", pins={}, settle_ms=0),
    "max1619": dict(file="max1619", addr=0x18, mode="byte", pins={}, settle_ms=0),
    "max6639": dict(file="max6639", addr=0x2c, mode="byte", pins={}, settle_ms=0),
    "max6650": dict(file="max6650", addr=0x1b, mode="byte", pins={}, settle_ms=0),
    "mcp3021": dict(file="mcp3021", addr=0x4d, mode="byte", pins={}, settle_ms=0),
    "sht21": dict(file="sht21", addr=0x40, mode="byte", pins={}, settle_ms=0),
    "sht3x": dict(file="sht3x", addr=0x44, mode="byte", pins={}, settle_ms=0),
    # ID (command ef c8 -> reads 0xf0, 0xf1): low 6 bits of 0xf1 must be 0x07
    "shtc1": dict(file="shtc1", addr=0x70, mode="byte", pins={0xf1: (0xc0, 0x07)}, settle_ms=0),
    # RATE (0x04) must be < 10; 0 (16 s) is the first accepted value
    "stts751": dict(file="stts751", addr=0x48, mode="byte", pins={0x04: (0x00, 0x00)}, settle_ms=0),
    # CONFIG (0x01): low 6 bits clear, or probe says -ENODEV
    "tc74": dict(file="tc74", addr=0x4d, mode="byte", pins={0x01: (0xc0, 0x00)}, settle_ms=0),
    "adm1022": dict(file="thmc50", addr=0x2c, mode="byte", pins={}, settle_ms=0),
    "tmp103": dict(file="tmp103", addr=0x70, mode="byte", pins={}, settle_ms=0),
    "tmp401": dict(file="tmp401", addr=0x4c, mode="byte", pins={}, settle_ms=0),
    "tmp421": dict(file="tmp421", addr=0x4c, mode="byte", pins={}, settle_ms=0),
    "tmp464": dict(file="tmp464", addr=0x48, mode="word", pins={}, settle_ms=0),
    # its files are on the client device (device_create_file()); the judge reads the client directory
    "w83l785ts": dict(file="w83l785ts", addr=0x2e, mode="byte", pins={}, settle_ms=0),
    # --- iio/accel ---
    # CHIP_ID (0x01) must read 0x13
    "da217": dict(file="da280", addr=0x26, mode="byte", pins={0x01: (0x00, 0x13)}, settle_ms=0),
    # CHIP_ID (0x0f) must read 0x13
    "da311": dict(file="da311", addr=0x26, mode="byte", pins={0x0f: (0x00, 0x13)}, settle_ms=0),
    # CHIP_ID (0x0f) must read 0x05, 0x06 or 0x07
    "dmard05": dict(file="dmard06", addr=0x1c, mode="byte", pins={0x0f: (0x00, 0x05)}, settle_ms=0),
    # CHIPID (0x18) must read 0x95
    "dmard09": dict(file="dmard09", addr=0x1d, mode="byte", pins={0x18: (0x00, 0x95)}, settle_ms=0),
    # STADR (0x12) must read 0x55 and STAINT (0x1c) 0xaa
    "dmard10": dict(file="dmard10", addr=0x18, mode="byte", pins={0x12: (0x00, 0x55), 0x1c: (0x00, 0xaa)}, settle_ms=0),
    # CHIP_ID (0x18) must read 0x01 and PRODUCT_CODE (0x3b) 0x19
    "mc3230": dict(file="mc3230", addr=0x4c, mode="byte", pins={0x18: (0x00, 0x01), 0x3b: (0x00, 0x19)}, settle_ms=0),
    "mma7660": dict(file="mma7660", addr=0x4c, mode="byte", pins={}, settle_ms=0),
    "mxc4005": dict(file="mxc4005", addr=0x15, mode="byte", pins={}, settle_ms=0),
    # probe writes OTPCTRL (0x3f) = 0x02, then polls it for bit 7: a stored write never sets it, so probe is always -ETIMEDOUT
    # "STK8312": dict(file="stk8312", addr=0x3d, mode="byte", pins={}, settle_ms=0),
    "stk8ba50": dict(file="stk8ba50", addr=0x18, mode="byte", pins={}, settle_ms=0),
    # --- iio/adc ---
    "ad7291": dict(file="ad7291", addr=0x20, mode="word", pins={}, settle_ms=0),
    "ltc2485": dict(file="ltc2485", addr=0x14, mode="byte", pins={}, settle_ms=0),
    "mcp3421": dict(file="mcp3422", addr=0x68, mode="byte", pins={}, settle_ms=0),
    # --- iio/dac ---
    "max517": dict(file="max517", addr=0x2c, mode="byte", pins={}, settle_ms=0),
    "mcp4725": dict(file="mcp4725", addr=0x60, mode="byte", pins={}, settle_ms=0),
    # --- iio/humidity ---
    "am2315": dict(file="am2315", addr=0x5c, mode="byte", pins={}, settle_ms=0),
    "hdc2010": dict(file="hdc2010", addr=0x40, mode="byte", pins={}, settle_ms=0),
    # ID (0x11) must read 0x50 (or 0xf0)
    "si7005": dict(file="si7005", addr=0x40, mode="byte", pins={0x11: (0x00, 0x50)}, settle_ms=0),
    # --- iio/light ---
    "al3010": dict(file="al3010", addr=0x1c, mode="byte", pins={}, settle_ms=0),
    "al3320a": dict(file="al3320a", addr=0x1c, mode="byte", pins={}, settle_ms=0),
    "apds9300": dict(file="apds9300", addr=0x39, mode="byte", pins={}, settle_ms=0),
    # ID (0x53) low byte must read 0x32
    "cm3232": dict(file="cm3232", addr=0x10, mode="byte", pins={0x53: (0x00, 0x32)}, settle_ms=0),
    "jsa1212": dict(file="jsa1212", addr=0x44, mode="byte", pins={}, settle_ms=0),
    "max44000": dict(file="max44000", addr=0x4a, mode="byte", pins={}, settle_ms=0),
    # DEVICE_ID LSB (0x08) must read 0x19 and MSB (0x09) 0x05
    "noa1305": dict(file="noa1305", addr=0x39, mode="byte", pins={0x08: (0x00, 0x19), 0x09: (0x00, 0x05)}, settle_ms=0),
    # probe needs client->irq; RESPONSE0 (0x11) cannot satisfy both the reset poll and the next command's sequence poll
    # "si1133": dict(file="si1133", addr=0x55, mode="byte", pins={0x00: (0x00, 0x33)}, settle_ms=0),
    # CHIP ID (0x3e) must read 0x13 (or 0x1d, 0x12, 0x51)
    "STK3310": dict(file="stk3310", addr=0x48, mode="byte", pins={0x3e: (0x00, 0x13)}, settle_ms=0),
    # ID (command 0x84): high nibble 0x0 (or 0x1)
    "tcs3414": dict(file="tcs3414", addr=0x39, mode="byte", pins={0x84: (0x0f, 0x00)}, settle_ms=0),
    # ID (command 0x92) must read 0x44 (or 0x4d)
    "tcs3472": dict(file="tcs3472", addr=0x39, mode="byte", pins={0x92: (0x00, 0x44)}, settle_ms=0),
    # CHIPID (command 0x92): high nibble must be 0x9
    "tsl2580": dict(file="tsl2583", addr=0x39, mode="byte", pins={0x92: (0x0f, 0x90)}, settle_ms=0),
    # no i2c_device_id table: the QNX shim binds by id table only
    # "tsl2591": dict(file="tsl2591", addr=0x29, mode="byte", pins={0xb2: (0x00, 0x50)}, settle_ms=0),
    # ID (command 0x8a): high nibble 0x8 (or 0x9, 0xa, 0xb)
    "tsl4531": dict(file="tsl4531", addr=0x39, mode="byte", pins={0x8a: (0x0f, 0x80)}, settle_ms=0),
    # CHIPID (0xb2) must read 0x26
    "usd5182": dict(file="us5182d", addr=0x39, mode="byte", pins={0xb2: (0x00, 0x26)}, settle_ms=0),
    "veml6030": dict(file="veml6030", addr=0x10, mode="byte", pins={}, settle_ms=0),
    # PART_ID (0x06) must read 0xb2
    "zopt2201": dict(file="zopt2201", addr=0x53, mode="byte", pins={0x06: (0x00, 0xb2)}, settle_ms=0),
    # --- iio/magnetometer ---
    "mmc35240": dict(file="mmc35240", addr=0x30, mode="byte", pins={}, settle_ms=0),
    # --- iio/potentiometer ---
    "ad5272-020": dict(file="ad5272", addr=0x2c, mode="byte", pins={}, settle_ms=0),
    "ds1803-010": dict(file="ds1803", addr=0x28, mode="byte", pins={}, settle_ms=0),
    "mcp4531-502": dict(file="mcp4531", addr=0x2e, mode="byte", pins={}, settle_ms=0),
    "cat5140-503": dict(file="tpl0102", addr=0x28, mode="byte", pins={}, settle_ms=0),
    # --- iio/pressure ---
    # INT_SRC (command 0x8d) bit DEV_RDY 0x40 set, or the soft reset in probe times out
    "hp206c": dict(file="hp206c", addr=0x76, mode="byte", pins={0x8d: (0xbf, 0x40)}, settle_ms=0),
    # ID word (ef c8 -> 0xf0..0xf2) 00 08 + crc8 0x38; OTP word (c7 f7 -> 0xc8..0xca) 9c [00] + crc8 0x78
    # (0xc8 = 0x9c is written by the driver); settle: let runtime PM's async suspend land first
    "icp10100": dict(file="icp10100", addr=0x63, mode="byte", pins={0xf0: (0x00, 0x00), 0xf1: (0x00, 0x08), 0xf2: (0x00, 0x38), 0xc9: (0x00, 0x00), 0xca: (0x00, 0x78)}, settle_ms=50),
    # SLAVE_ADDR (0x88) bits 6:0 must read 0x77
    "t5403": dict(file="t5403", addr=0x77, mode="byte", pins={0x88: (0x80, 0x77)}, settle_ms=0),
    # --- iio/temperature ---
    "max30208": dict(file="max30208", addr=0x50, mode="byte", pins={}, settle_ms=0),
    "mcp9600": dict(file="mcp9600", addr=0x60, mode="word", pins={}, settle_ms=0),
    "mlx90614": dict(file="mlx90614", addr=0x5a, mode="byte", pins={}, settle_ms=0),
    # MANUFACTURER_ID (word 0xfe) must read 0x5449 and DEVICE_ID (word 0xff) 0x0067
    "tmp006": dict(file="tmp006", addr=0x40, mode="word", pins={0x1fc: (0x00, 0x54), 0x1fd: (0x00, 0x49), 0x1fe: (0x00, 0x00), 0x1ff: (0x00, 0x67)}, settle_ms=0),
    # MANUFACTURER_ID (word 0x1e) must read 0x5449 and DEVICE_ID (word 0x1f) 0x0078
    "tmp007": dict(file="tmp007", addr=0x40, mode="word", pins={0x3c: (0x00, 0x54), 0x3d: (0x00, 0x49), 0x3e: (0x00, 0x00), 0x3f: (0x00, 0x78)}, settle_ms=0),
}

STATE_SIZE = {"byte": 256, "word": 512}


def chips(drv):
    """[(address, mode)]: the driver's chip first"""
    return [(drv["addr"], drv["mode"])] + drv.get("more", [])


def make_states(drv, n, seed):
    """{address: [image per state]}; the pins apply to the driver's own chip"""
    rng = random.Random(f"{seed}:{drv['file']}")
    states = {}
    for addr, mode in chips(drv):
        states[addr] = []
        for _ in range(n):
            img = bytearray(rng.getrandbits(8) for _ in range(STATE_SIZE[mode]))
            for off, (keep, bits) in (drv["pins"].items() if addr == drv["addr"] else ()):
                img[off] = (img[off] & keep) | bits
            states[addr].append(bytes(img))
    return states


def load_chips(drv, d, states_dir):
    if drv.get("bus"):      # tools/bench.py absent: the bus has a chip, but not at the driver's address
        return "  true"
    return "\n".join(f"  dd if={states_dir}/states-{a:02x}.bin of={d}/chip-0x{a:02x} bs={STATE_SIZE[m]} skip=$i count=1 2>/dev/null"
                     for a, m in chips(drv))


def chip_list(drv):
    if drv.get("bus"):
        return drv["bus"]
    return ",".join(f"0x{a:02x}:{m}" for a, m in chips(drv))


def loop(n, body):
    return f"i=0\nwhile [ $i -lt {n} ]; do\n  echo \"=== $i\"\n{body}\n  i=$((i+1))\ndone\n"


def linux_script(name, drv, n, states_dir=LINUX_BUILD):
    a = drv["addr"]
    body = f"""{load_chips(drv, "$D", states_dir)}
  echo > $D/log
  # udev loads every module whose id table names the chip (ina2xx_adc claims "ina219" too):
  # unload the others, so the driver under test is the one that binds
  for m in $(modprobe -R i2c:{name} 2>/dev/null); do [ "$m" = "{drv['file']}" ] || rmmod "$m" 2>/dev/null; done
  dmesg -C
  echo {name} 0x{a:02x} > /sys/bus/i2c/devices/i2c-$B/new_device
  C=/sys/bus/i2c/devices/$B-{a:04x}
  if [ -e $C/driver ]; then echo bound > /tmp/ferry-probe; else echo failed > /tmp/ferry-probe; fi
  set -- probe=/tmp/ferry-probe client=$C
  for d in $C/iio:device*; do [ -d "$d" ] && set -- "$@" iio=$d; done
  for d in $C/hwmon/hwmon*; do [ -d "$d" ] && set -- "$@" hwmon=$d; done
  {LINUX_BUILD}/ferry-cat -s {drv['settle_ms']} {drv.get('cat', '')} "$@"
  echo '--- log'
  cat $D/log
  echo 0x{a:02x} > /sys/bus/i2c/devices/i2c-$B/delete_device
  echo '--- san'
  dmesg | grep -E "UBSAN:|BUG:|Oops|WARNING:|Unable to handle"
  true"""
    return f"""set -u
rmmod ferry_i2c 2>/dev/null
insmod {LINUX_BUILD}/ferry_i2c.ko chips={chip_list(drv)} || exit 1
# the driver is built from the same source the QNX side runs; what it needs (industrialio,
# regmap-i2c, ...) comes from the distro
rmmod {drv['file']} 2>/dev/null
for m in $(modinfo -F depends {LINUX_BUILD}/drivers/{drv['file']}.ko | tr , ' '); do modprobe $m || exit 1; done
insmod {LINUX_BUILD}/drivers/{drv['file']}.ko || exit 1
D=/sys/kernel/debug/ferry
B=$(cat $D/bus)
""" + loop(n, body)


def qnx_script(name, drv, n, exe=None):
    a = drv["addr"]
    exe = exe or f"{QNX_DIR}/ferry-{drv['file']}"
    body = f"""{load_chips(drv, "$D", QNX_DIR)}
  echo > $D/log
  rm -f {QNX_DIR}/probe
  {exe} -b /dev/i2c9 -a 0x{a:02x} -n {name} -o {QNX_DIR}/probe 2>{QNX_DIR}/err &
  P=$!
  {QNX_DIR}/ferry-cat -w 30000 -s {drv['settle_ms']} {drv.get('cat', '')} probe={QNX_DIR}/probe client=/sys/bus/i2c/devices/1-{a:04x} iio=/sys/bus/iio/devices/iio:device0 hwmon=/sys/class/hwmon/hwmon0
  echo '--- log'
  cat $D/log
  echo '--- san'
  if kill $P 2>/dev/null; then wait $P 2>/dev/null; else wait $P; echo "died $?"; fi
  grep "runtime error" {QNX_DIR}/err
  true"""
    return f"""export LD_LIBRARY_PATH={QNX_DIR}
slay -f i2c-ferry ferry-{drv['file']} >/dev/null 2>&1
sleep 1
{QNX_DIR}/i2c-ferry -c {chip_list(drv)} </dev/null >{QNX_DIR}/i2c-ferry.log 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
D=/dev/ferry
""" + loop(n, body)


class RunError(Exception):
    pass


def to_qnx(paths, dest=QNX_DIR):
    subprocess.run(["scp", "-q", "-i", str(REPO / "env/out/qnxvm_key"), "-o", "StrictHostKeyChecking=no",
                    "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "-P", "2222",
                    *map(str, paths), f"root@127.0.0.1:{dest}/"], check=True)


def write_states(states, d):
    """the images as one file per chip, states-<addr>.bin, in d; their paths"""
    d.mkdir(parents=True, exist_ok=True)
    paths = []
    for addr, images in states.items():
        path = d / f"states-{addr:02x}.bin"
        path.write_bytes(b"".join(images))
        paths.append(path)
    return paths


def ub_both(drv, lsan, qnx_san):
    """sites in the driver's own code that both sides' UBSAN caught: lsan is Linux's, over all
    states (the kernel reports a site once per module load), qnx_san one state's lines"""
    return sorted(k for k in san_sites(qnx_san) if k in lsan and f" at {drv['file']}.c:" in k)


def run(cmd, script):
    p = subprocess.run(cmd, input=script, capture_output=True, text=True)
    if p.returncode != 0:
        raise RunError(f"{' '.join(cmd)} failed ({p.returncode}):\n{p.stderr[-2000:]}")
    return p.stdout


def parse(out):
    """{state: (files, log, san)}; files is {label: text}, log a list of bus messages, san what
    the sanitizer and the crash paths reported"""
    runs, cur, part = {}, None, None
    for line in out.splitlines():
        if line.startswith("=== "):
            cur = int(line[4:])
            runs[cur] = ({}, [], [])
            part = 0
        elif cur is None:
            continue
        elif line in ("--- log", "--- san"):
            part = 1 if line == "--- log" else 2
        elif part:
            runs[cur][part].append(line)
        elif "\t" in line:
            label, text = line.split("\t", 1)
            runs[cur][0][label] = text
    return runs


# the kernel's UBSAN names and libubsan's messages for the same checks
UBSAN_KINDS = {"array-index-out-of-bounds": "index out of bounds", "shift-out-of-bounds": "shift out of bounds",
               "invalid-load": "invalid load"}


def ubsan_kind(message):
    if message.startswith("index "):
        return "index out of bounds"
    if "shift" in message:
        return "shift out of bounds"
    if message.startswith("load of value"):
        return "invalid load"
    return message


def san_sites(lines):
    """{site: message}: a site is the check and the source line, the same on both sides for
    the driver's own code. The kernel reports each site once per module load, libubsan once per
    process: compare a driver's sites over all its states."""
    out = {}
    for line in lines:
        m = re.search(r"UBSAN: ([\w-]+) in (\S+?):(\d+):\d+", line)
        if m:
            out.setdefault(f"{UBSAN_KINDS.get(m[1], m[1])} at {Path(m[2]).name}:{m[3]}", line.strip())
            continue
        m = re.search(r"(\S+?):(\d+):\d+: runtime error: (.*)", line)
        if m:
            out.setdefault(f"{ubsan_kind(m[3])} at {Path(m[1]).name}:{m[2]}", m[3])
            continue
        m = re.fullmatch(r"died (\d+)", line)
        if m:
            out.setdefault(f"driver process ended on its own, status {m[1]}", line)
        elif line.strip():
            out.setdefault(re.sub(r"^\[[ \d.]+\] ", "", line.strip())[:120], line)
    return out


def transactions(log):
    """the bus log as transactions: a register-pointer write and the read after it are one"""
    out, i = [], 0
    while i < len(log):
        if (i + 1 < len(log) and log[i][:1] == "w" and log[i + 1][:1] == "r"
                and log[i].split()[1:2] == log[i + 1].split()[1:2]):
            out.append(log[i] + " | " + log[i + 1])
            i += 2
        else:
            out.append(log[i])
            i += 1
    return out


def is_read(t):
    return t.startswith("r") or " | r" in t


def collapse(log):
    """the transactions without repeats that are timing: a run of one transaction (how often a
    time-bounded poll repeats before its timeout; Linux does not agree with itself on it from run
    to run), and a read identical to an earlier one (a register-file chip answers it the same
    and nothing changes; whether a driver re-reads or keeps its cached value depends on its
    clock). A write is never dropped unless it repeats the one just before it."""
    out, seen = [], set()
    for x in transactions(log):
        if (out and x == out[-1]) or (is_read(x) and x in seen):
            continue
        out.append(x)
        seen.add(x)
    return out


def zero_length(m):
    return m[:1] == "w" and len(m.split()) == 2


def compare(lx, qx):
    """(differences as short lines, class): class is "same"; "timing" when the files match and
    the bus logs differ only in repeats (see collapse); "zero-length" when, besides, Linux sent
    zero-length writes that QNX's I2C framework answers itself and never passes to the bus
    driver (ferry-i2ctest shows this); else "differ".
    """
    diffs = []
    for label in sorted(set(lx[0]) | set(qx[0])):
        a, b = lx[0].get(label, "(absent)"), qx[0].get(label, "(absent)")
        if a != b:
            diffs.append(f"{label}: linux {a!r} qnx {b!r}")
    if lx[1] == qx[1]:
        return diffs, "differ" if diffs else "same"
    if not diffs and collapse(lx[1]) == collapse(qx[1]):
        return [f"bus: the same but for repeats: linux {len(lx[1])} messages, qnx {len(qx[1])}"], "timing"
    zl = [m for m in lx[1] if zero_length(m)]
    if not diffs and zl and not any(zero_length(m) for m in qx[1]) and \
            collapse([m for m in lx[1] if not zero_length(m)]) == collapse(qx[1]):
        return [f"bus: the same but for {len(zl)} zero-length writes, which QNX's I2C framework does not pass on"], "zero-length"
    diffs.append(f"bus: linux {lx[1]} qnx {qx[1]}")
    return diffs, "differ"


MAX_ERRNO = 4095


def findings(files):
    """driver bugs the Linux side shows on its own: an error that no errno can be (a value
    returned where an error code belongs, as in v6.8 dps310's negative temperatures)"""
    out = []
    for label, text in sorted(files.items()):
        m = re.fullmatch(r"!E(\d+)", text)
        if m and int(m.group(1)) > MAX_ERRNO:
            out.append(f"{label}: read() failed with {m.group(1)}, past MAX_ERRNO: a value returned as an error")
    return out


def judge(name, n, seed, write=False):
    drv = {**DRIVERS[name], "cat": "-W"} if write else DRIVERS[name]
    out = RESULTS.parent / "judge-write" if write else RESULTS
    states = make_states(drv, n, seed)
    to_qnx(write_states(states, LINUX_BUILD))
    with ThreadPoolExecutor(2) as pool:
        lx = pool.submit(run, ["colima", "ssh", "--", "sudo", "sh"],
                         linux_script(name, drv, n))
        qx = pool.submit(run, [str(REPO / "env/qnx-ssh.sh"), "sh"], qnx_script(name, drv, n))
        lx_runs, qx_runs = parse(lx.result()), parse(qx.result())
    lsan = {}
    for i in sorted(lx_runs):
        for k, v in san_sites(lx_runs[i][2]).items():
            lsan.setdefault(k, (i, v))
    results = []
    for i in range(n):
        if i not in lx_runs or i not in qx_runs:
            results.append(dict(state=i, same=False, diffs=["run incomplete"]))
            continue
        d, cls = compare(lx_runs[i], qx_runs[i])
        timing = cls == "timing"
        # values read after undefined behaviour that both sides' UBSAN caught in the driver's
        # own code (an index past an array reads whatever lies beyond it) need not agree
        ub = ub_both(drv, lsan, qx_runs[i][2])
        undefined = cls == "differ" and bool(ub)
        results.append(dict(state=i, same=not d, timing=timing, undefined=undefined, ub=ub, cls=cls, diffs=d,
                            probe=lx_runs[i][0].get("probe"),
                            files=len(lx_runs[i][0]) - 1, bus=len(lx_runs[i][1]),
                            findings=findings(lx_runs[i][0]),
                            san=dict(linux=lx_runs[i][2], qnx=qx_runs[i][2]),
                            images={f"{a:02x}": imgs[i].hex() for a, imgs in states.items()},
                            linux=lx_runs[i][0], linux_bus=lx_runs[i][1],
                            # QNX's side in full where it is not the same as Linux's
                            qnx=qx_runs[i][0] if d else None, qnx_bus=qx_runs[i][1] if d else None))
    same = sum(r["same"] for r in results)
    timing = sum(r.get("timing", False) for r in results)
    undefined = sum(r.get("undefined", False) for r in results)
    zerolen = sum(r.get("cls") == "zero-length" for r in results)
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{name}.json").write_text(json.dumps(dict(driver=name, seed=seed, states=n, same=same, timing=timing,
                                                          undefined=undefined, zero_length=zerolen, results=results), indent=1))
    print(f"{name}: {same}/{n} states identical" + (f", {timing} more the same but for repeated reads and polls" if timing else "")
          + (f", {undefined} more differ only after undefined behaviour both sides caught" if undefined else "")
          + (f", {zerolen} more the same but for zero-length writes QNX does not pass on" if zerolen else ""))
    found = sorted({f for r in results for f in r.get("findings", [])})
    for f in found[:3]:
        print(f"  linux driver bug: {f}")
    qsan = {}
    for i in sorted(qx_runs):
        for k, v in san_sites(qx_runs[i][2]).items():
            qsan.setdefault(k, (i, v))
    for site in sorted(set(lsan) | set(qsan)):
        side = "both sides" if site in lsan and site in qsan else "linux only" if site in lsan else "qnx only"
        state, msg = qsan.get(site) or lsan[site]
        print(f"  sanitizer, {side}: {site} (state {state}: {msg})")
    for r in [r for r in results if r.get("cls", "differ") == "differ" and not r.get("undefined")][:3]:
        print(f"  state {r['state']}:")
        for d in r["diffs"][:6]:
            print(f"    {d}")
    return same + timing + undefined == n


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("drivers", nargs="*", default=list(DRIVERS))
    ap.add_argument("-n", type=int, default=100, help="chip states per driver")
    ap.add_argument("--seed", default="1")
    ap.add_argument("--write", action="store_true",
                    help="also write each writable file back with what it reads, then read all again "
                         "(results/judge-write/)")
    args = ap.parse_args()
    ok = True
    for d in args.drivers:
        try:
            ok = judge(d, args.n, args.seed, args.write) and ok
        except RunError as e:
            print(f"{d}: not judged: {e}")
            ok = False
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
