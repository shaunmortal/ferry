#!/usr/bin/env python3
"""Priority inversion through a Ferry driver, with QNX's priority inheritance on and off.

ferry-bh1750 (its own priority 10) and the I2C bus driver run on CPU 0. In each trial a CPU hog
at priority 30 spins on CPU 0, a reader at priority 50, also on CPU 0, reads in_illuminance_raw
once (the driver sleeps about 120 ms in it), and a timer at priority 60 ends the hog 2 s later.
With the driver's channel made as usual, QNX runs the driver at its reader's priority, 50, above
the hog: the read ends first. With the channel made with _NTO_CHF_FIXED_PRIORITY (the shim does
so when FERRY_FIXED_PRIORITY=1), the driver keeps its own 10, below the hog, and the read ends
only after the hog. Only the order is recorded, no timing. Saved to results/inversion-demo.json.

    python3 ferry/tools/inversion_demo.py [trials]
"""
import json
import sys
import time
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import DRIVERS, LINUX_BUILD, QNX_DIR, RESULTS, run, to_qnx, write_states  # noqa: E402
from prio_demo import FILE, NAME, QNX, state  # noqa: E402

HOG, READER, TIMER = 30, 50, 60
OUT = RESULTS.parent / "inversion-demo.json"
MODES = {"inherit": "", "fixed": "FERRY_FIXED_PRIORITY=1 "}


def qnx_script(trials, tag):
    a, d = DRIVERS[NAME]["addr"], QNX_DIR
    runs = []
    for mode, env in MODES.items():
        probe = f"{d}/probe-inv-{mode}-{tag}"
        runs.append(f"""{env}on -C 0 {d}/ferry-{NAME} -b /dev/i2c9 -a 0x{a:02x} -n {NAME} -o {probe} 2>/dev/null &
P=$!
waitfor {probe} 30 >/dev/null || exit 1
echo "PROBE {mode} $(cat {probe})"
t=0
while [ $t -lt {trials} ]; do
  rm -f /tmp/inv.log
  on -p {HOG} -C 0 sh -c 'while :; do :; done' &
  H=$!
  sleep 1
  on -p {READER} -C 0 sh -c "read v < {FILE}; echo read >> /tmp/inv.log" &
  R=$!
  on -p {TIMER} sh -c "sleep 2; echo hog >> /tmp/inv.log; kill $H"
  wait $R
  echo "ORDER {mode} $(tr '\\n' ' ' < /tmp/inv.log)"
  t=$((t + 1))
done
kill $P; wait $P 2>/dev/null""")
    return f"""export LD_LIBRARY_PATH={d}
slay -f i2c-ferry ferry-{NAME} >/dev/null 2>&1
sleep 1
on -C 0 {d}/i2c-ferry -c 0x{a:02x}:{DRIVERS[NAME]['mode']} </dev/null >/dev/null 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
dd if={d}/states-{a:02x}.bin of=/dev/ferry/chip-0x{a:02x} bs=512 count=1 2>/dev/null
{chr(10).join(runs)}
slay -f i2c-ferry >/dev/null 2>&1
true"""


def main():
    trials = int(sys.argv[1]) if len(sys.argv) > 1 else 10
    to_qnx(write_states(state(1), LINUX_BUILD / "prio-demo"))
    out = run(QNX, qnx_script(trials, int(time.time())))
    probes = dict(line.split()[1:3] for line in out.splitlines() if line.startswith("PROBE "))
    orders = [line.split()[1:] for line in out.splitlines() if line.startswith("ORDER ")]
    first = Counter((o[0], o[1] if len(o) > 1 else "none") for o in orders)
    got = {m: dict(probe=probes.get(m), trials=sum(n for (mm, _), n in first.items() if mm == m),
                   read_first=first[(m, "read")], hog_first=first[(m, "hog")]) for m in MODES}
    ok = all(g["probe"] == "bound" and g["trials"] == trials for g in got.values()) and \
        got["inherit"]["read_first"] == trials and got["fixed"]["hog_first"] == trials
    OUT.write_text(json.dumps(dict(driver=NAME, file=FILE, priorities=dict(driver=10, hog=HOG, reader=READER,
                                   timer=TIMER), cpu=0, results=got, orders=orders, ok=ok), indent=1))
    for m, g in got.items():
        print(f"{m:8} the priority-{READER} read ended before the priority-{HOG} hog in {g['read_first']} of {g['trials']}")
    print("as QNX priority inheritance has it" if ok else f"NOT AS EXPECTED, see {OUT}")


if __name__ == "__main__":
    main()
