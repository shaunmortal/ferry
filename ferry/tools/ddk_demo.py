#!/usr/bin/env python3
"""The bus is the only part a board changes. Linux's bmp280 driver, unmodified, runs as
ferry-bmp280 on a second I2C master driver built on the QNX I2C DDK: target/i2c-sim, written for
another project, whose BMP280-compatible chip computes its registers from a physical truth with
the datasheet's formulas. Each reading is compared with that truth, taken just before and just
after it, and i2c-sim's bus counters show the driver's traffic went through it.

    python3 ferry/tools/ddk_demo.py          (starts i2c-sim at /dev/i2c1 unless a bus is there)

Writes results/ddk-demo.json.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import QNX_DIR, RESULTS, run  # noqa: E402

QNX = [str(RESULTS.parent.parent / "env/qnx-ssh.sh"), "sh"]
SIMCTL = f"{QNX_DIR}/simctl"
OUT = RESULTS.parent / "ddk-demo.json"
READS = 5

SCRIPT = f"""export LD_LIBRARY_PATH={QNX_DIR}
slay -f ferry-bmp280 >/dev/null 2>&1
[ -e /dev/i2c1 ] || {{ {QNX_DIR}/i2c-sim --u 1 </dev/null >/dev/null 2>&1 & waitfor /dev/i2c1 5 >/dev/null; }}
rm -f {QNX_DIR}/probe-ddk
echo "bus $({SIMCTL} json)"
{QNX_DIR}/ferry-bmp280 -b /dev/i2c1 -a 0x76 -n bmp280 -o {QNX_DIR}/probe-ddk 2>{QNX_DIR}/err-ddk &
P=$!
waitfor {QNX_DIR}/probe-ddk 5 >/dev/null
echo "probe $(cat {QNX_DIR}/probe-ddk)"
D=
for d in /sys/bus/iio/devices/iio:device*; do [ "$(cat $d/name)" = bmp280 ] && D=$d; done
i=0
while [ -n "$D" ] && [ $i -lt {READS} ]; do
  echo "truth $({SIMCTL} json)"
  echo "read $(cat $D/in_temp_input) $(cat $D/in_pressure_input)"
  echo "truth $({SIMCTL} json)"
  i=$((i+1))
done
echo "bus $({SIMCTL} json)"
kill $P 2>/dev/null; true
"""


def truth(line):
    t = json.loads(line.split(" ", 1)[1])
    return t["truth_centi_c"] / 100, t["truth_pa"] / 100


def main():
    lines = run(QNX, SCRIPT).splitlines()
    probe = next(ln.split(" ", 1)[1] for ln in lines if ln.startswith("probe "))
    bus = [json.loads(ln.split(" ", 1)[1]) for ln in lines if ln.startswith("bus ")]
    readings = []
    for i, ln in enumerate(lines):
        if not ln.startswith("read "):
            continue
        milli_c, kpa = ln.split()[1:3]
        (t0, p0), (t1, p1) = truth(lines[i - 1]), truth(lines[i + 1])
        temp, hpa = int(milli_c) / 1000, float(kpa) * 10
        # the error against the nearer of the two truths around the read
        readings.append(dict(temp_c=temp, pressure_hpa=round(hpa, 4), truth=[[t0, p0], [t1, p1]],
                             temp_err=round(min(abs(temp - t0), abs(temp - t1)), 4),
                             pressure_err=round(min(abs(hpa - p0), abs(hpa - p1)), 4)))
    out = dict(driver="bmp280 (Linux v6.8, unmodified)", bus="/dev/i2c1: target/i2c-sim, QNX I2C DDK",
               probe=probe, readings=readings,
               bus_reads=bus[-1]["reads"] - bus[0]["reads"], bus_writes=bus[-1]["writes"] - bus[0]["writes"])
    OUT.write_text(json.dumps(out, indent=1) + "\n")
    for r in readings:
        print(f"bmp280 {r['temp_c']:7.3f} C {r['pressure_hpa']:9.3f} hPa   truth {r['truth'][0][0]:6.2f} C "
              f"{r['truth'][0][1]:8.2f} hPa   error {r['temp_err']:.3f} C {r['pressure_err']:.3f} hPa")
    print(f"probe {probe}; through i2c-sim: {out['bus_reads']} reads, {out['bus_writes']} writes")
    return 0 if readings and probe == "bound" else 1


if __name__ == "__main__":
    sys.exit(main())
