#!/usr/bin/env python3
"""QNX priority inheritance through a Ferry driver. ferry-bh1750 serves its sysfs files from one
thread; readers at priority 50, at 5, and at both together read in_illuminance_raw (each read
waits ~120 ms in the driver's msleep()), while pidin, at priority 60, records the priority of the
driver's thread, of the I2C bus driver's, and of every reader blocked on the driver. A QNX server
thread runs at the priority of the client it serves, and is raised to that of a higher-priority
client that waits for it, so a priority-5 read never holds a priority-50 one back at priority 5.
pidin's listing is not atomic: each sample is two listings back to back, used only when they
agree. Only priorities are recorded, no timing. Saved to results/prio-demo.json.

    python3 ferry/tools/prio_demo.py [seed]
"""
import json
import re
import sys
import time
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import DRIVERS, LINUX_BUILD, QNX_DIR, RESULTS, make_states, run, to_qnx, write_states  # noqa: E402
from sensors_demo import ROOM  # noqa: E402

NAME = "bh1750"
FILE = "/sys/bus/iio/devices/iio:device0/in_illuminance_raw"
OWN, HIGH, LOW, SAMPLER = 10, 50, 5, 60      # the driver's own priority, the readers', pidin's
PHASES = [(HIGH,), (LOW,), (LOW, HIGH)]      # in the last, the low reader starts first
READS = 30
MAX_SAMPLES = 400
QNX = [str(RESULTS.parent.parent / "env/qnx-ssh.sh"), "sh"]
OUT = RESULTS.parent / "prio-demo.json"
# pidin -F '%a %b %N %p %J %B': pid tid name priority+policy state blocked-on
ROW = re.compile(r"^\s*(\d+)\s+(\d+)\s+(\S+)\s+(\d+)[a-z]\s+(\S+)\s*(\d*)")


def state(seed):
    drv = DRIVERS[NAME]
    img = bytearray(make_states(drv, 1, seed)[drv["addr"]][0])
    for off, byte in ROOM[NAME].items():
        img[off] = byte
    return {drv["addr"]: [bytes(img)]}


def qnx_script(probe):
    a = DRIVERS[NAME]["addr"]
    # the driver ($P), the bus driver, and the readers blocked on the driver
    ps = 'pidin -F \'%a %b %N %p %J %B\' | grep -e ferry-' + NAME + ' -e i2c-ferry -e \\" $P \\"'
    snap = f'on -p {SAMPLER} sh -c "{ps}; echo ,; {ps}; echo ."'
    reader = 'on -p {p} sh -c "i=0; while [ \\$i -lt {n} ]; do read v < {f}; i=\\$((i+1)); done" & R="$R $!"'
    phases = "\n".join(f"""echo "=== {' '.join(map(str, ps_))}"
R=
{chr(10).join(reader.format(p=p, n=READS, f=FILE) for p in ps_)}
n=0; while [ $n -lt {MAX_SAMPLES} ] && kill -0 $R 2>/dev/null; do {snap}; n=$((n+1)); done
wait $R
echo "=== after"; {snap}""" for ps_ in PHASES)
    return f"""export LD_LIBRARY_PATH={QNX_DIR}
slay -f i2c-ferry ferry-{NAME} >/dev/null 2>&1
sleep 1
{QNX_DIR}/i2c-ferry -c 0x{a:02x}:{DRIVERS[NAME]['mode']} </dev/null >/dev/null 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
dd if={QNX_DIR}/states-{a:02x}.bin of=/dev/ferry/chip-0x{a:02x} bs=512 count=1 2>/dev/null
{QNX_DIR}/ferry-{NAME} -b /dev/i2c9 -a 0x{a:02x} -n {NAME} -o {probe} 2>/dev/null &
P=$!
waitfor {probe} 30 >/dev/null || exit 1
echo "=== idle"; {snap}
{phases}
slay -f i2c-ferry ferry-{NAME} >/dev/null 2>&1
true"""


def parse(out):
    """[(phase, [sample])]; a sample is [(pid, tid, name, priority, state, blocked-on pid)], kept
    only when its two listings agree"""
    phases, first, sample = [], None, []
    for line in out.splitlines():
        if line.startswith("=== "):
            phases.append((line[4:], []))
        elif line == ",":
            first, sample = sample, []
        elif line == "." and phases:
            if sample == first:
                phases[-1][1].append(sample)
            first, sample = None, []
        elif (m := ROW.match(line)):
            pid, tid, name, prio, st, on = m.groups()
            sample.append((int(pid), int(tid), name, int(prio), st, int(on) if on else None))
    return phases


def driver_thread(sample):
    return next((r for r in sample if r[2] == f"ferry-{NAME}"), None)


def classify(sample):
    """(case, driver priority, expected priority), or None when no one reader is being served.
    served: one reader is being served (REPLY on the driver) and none with a higher priority
    waits; boosted: one with a higher priority waits (SEND on the driver)"""
    drv = driver_thread(sample)
    if not drv:
        return None
    served = [r[3] for r in sample if r[4] == "REPLY" and r[5] == drv[0]]
    waiting = [r[3] for r in sample if r[4] == "SEND" and r[5] == drv[0]]
    if len(served) != 1:
        return None
    if waiting and max(waiting) > served[0]:
        return ("boosted", drv[3], max(waiting))
    return ("served", drv[3], served[0])


def summary(phases):
    cases, wrong = Counter(), []
    for label, samples in phases:
        for s in samples:
            c = classify(s)
            if c:
                cases[(label, c[0])] += 1
                if c[1] != c[2]:
                    wrong.append(dict(phase=label, case=c[0], driver=c[1], expected=c[2], sample=s))
    idle = next((driver_thread(s)[3] for label, ss in phases if label == "idle" for s in ss if driver_thread(s)), None)
    return cases, wrong, idle


def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    to_qnx(write_states(state(seed), LINUX_BUILD / "prio-demo"))
    phases = parse(run(QNX, qnx_script(f"{QNX_DIR}/probe-prio-{int(time.time())}")))
    cases, wrong, idle = summary(phases)
    both = " ".join(map(str, PHASES[2]))
    ok = not wrong and idle == OWN and cases[(both, "boosted")] > 0 and \
        cases[(str(HIGH), "served")] > 0 and cases[(str(LOW), "served")] > 0
    OUT.write_text(json.dumps(dict(seed=seed, driver=NAME, file=FILE, own=OWN, phases=phases,
                                   cases={f"{p}/{c}": n for (p, c), n in cases.items()},
                                   wrong=wrong, ok=ok), indent=1))
    print(f"idle: ferry-{NAME} at its own priority, {idle}")
    for label, case in sorted(cases):
        what = ("serving a reader, at the reader's priority" if case == "served" else
                f"serving the priority-{LOW} reader, at {HIGH}: the priority of the reader waiting")
        print(f"readers at {label}: {cases[(label, case)]} samples of ferry-{NAME} {what}")
    for label, samples in phases:
        bus = sorted({r[3] for smp in samples for r in smp if r[2] == "i2c-ferry" and r[1] == 1})
        if label in ("50", "5", both):
            print(f"readers at {label}: i2c-ferry, the bus driver it calls, at {', '.join(map(str, bus))}")
    print("as QNX priority inheritance has it" if ok else f"NOT AS EXPECTED: {len(wrong)} samples, see {OUT}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
