#!/usr/bin/env python3
"""secpol, enforced: ferry_si7020_t and ferry_tmp102_t are restricted types on the target (see
README, secpol), and each may attach only its own driver's sysfs paths. This starts ferry-si7020
and ferry-tmp102 each in its own type (both bind and serve), then ferry-tmp102 in si7020's type
(QNX refuses its paths), then ferry-tmp102 as root, whose type is unrestricted (it binds again:
what stops it is the policy). Saved to results/secpol-demo.json.

    python3 ferry/tools/secpol_demo.py [seed]
"""
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import DRIVERS, LINUX_BUILD, QNX_DIR, RESULTS, make_states, run, to_qnx, write_states  # noqa: E402
from sensors_demo import ROOM  # noqa: E402

QNX = [str(RESULTS.parent.parent / "env/qnx-ssh.sh"), "sh"]
OUT = RESULTS.parent / "secpol-demo.json"
FILES = {"si7020": "/sys/bus/iio/devices/iio:device0/in_humidityrelative_raw",
         "tmp102": "/sys/class/hwmon/hwmon0/temp1_input"}
# (label, driver, secpol type or None for root's, expected probe result)
CASES = [("si7020 in its own type", "si7020", "ferry_si7020_t", "bound"),
         ("tmp102 in its own type", "tmp102", "ferry_tmp102_t", "bound"),
         ("tmp102 in si7020's type", "tmp102", "ferry_si7020_t", "failed"),
         ("tmp102 as root (unrestricted)", "tmp102", None, "bound")]


def states(seed):
    out = {}
    for name in FILES:
        drv = DRIVERS[name]
        img = bytearray(make_states(drv, 1, seed)[drv["addr"]][0])
        for off, byte in ROOM[name].items():
            img[off] = byte
        out[drv["addr"]] = [bytes(img)]
    return out


def qnx_script(tag):
    chips = ",".join(f"0x{DRIVERS[n]['addr']:02x}:{DRIVERS[n]['mode']}" for n in FILES)
    load = "\n".join(f"dd if={QNX_DIR}/states-{DRIVERS[n]['addr']:02x}.bin of=/dev/ferry/chip-0x{DRIVERS[n]['addr']:02x} "
                     f"bs=512 count=1 2>/dev/null" for n in FILES)
    cases = []
    for k, (label, name, typ, _) in enumerate(CASES):
        drv, probe = DRIVERS[name], f"{QNX_DIR}/secpol-{tag}-{k}"
        on = f"on -T {typ} " if typ else ""
        cases.append(f"""echo "=== {k}"
{on}{QNX_DIR}/ferry-{drv['file']} -b /dev/i2c9 -a 0x{drv['addr']:02x} -n {name} -o {probe} 2>{probe}.err &
P=$!
waitfor {probe} 30 >/dev/null
echo "probe $(cat {probe} 2>/dev/null)"
echo "runs-as $(pidin -p $P -F '%_' 2>/dev/null | tail -1)"
echo "read $(cat {FILES[name]} 2>&1)"
echo "err $(head -1 {probe}.err)"
kill $P 2>/dev/null; wait $P 2>/dev/null""")
    return f"""export LD_LIBRARY_PATH={QNX_DIR}
echo "=== config"
grep ferry_ /data/var/secpol/config
slay -f i2c-ferry ferry-si7020 ferry-tmp102 >/dev/null 2>&1
sleep 1
{QNX_DIR}/i2c-ferry -c {chips} </dev/null >/dev/null 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
{load}
{chr(10).join(cases)}
slay -f i2c-ferry >/dev/null 2>&1
true"""


def parse(out):
    sections, cur = {}, None
    for line in out.splitlines():
        if line.startswith("=== "):
            cur = line[4:]
            sections[cur] = {} if cur != "config" else []
        elif cur == "config":
            sections[cur].append(line.strip())
        elif cur is not None and " " in line:
            key, val = line.split(" ", 1)
            sections[cur][key] = val.strip()
        elif cur is not None:
            sections[cur][line.strip()] = ""
    return sections


def main():
    seed = int(sys.argv[1]) if len(sys.argv) > 1 else 1
    to_qnx(write_states(states(seed), LINUX_BUILD / "secpol-demo"))
    got = parse(run(QNX, qnx_script(int(time.time()))))
    restricted = [ln for ln in got.get("config", []) if ln.endswith("restricted")]
    rows, ok = [], bool(restricted)
    for k, (label, name, typ, want) in enumerate(CASES):
        r = got.get(str(k), {})
        rows.append(dict(case=label, driver=name, type=typ, want=want, **r))
        ok &= r.get("probe") == want
        print(f"{label:32} probe {r.get('probe', '?'):6}  read {r.get('read', '')[:40]:40}  {r.get('err', '')[:90]}")
    print("restricted types: " + ", ".join(ln.split()[1] for ln in restricted) if restricted else "no ferry type is restricted")
    OUT.write_text(json.dumps(dict(seed=seed, restricted=restricted, cases=rows, ok=ok), indent=1))
    print("as the policy says" if ok else f"NOT AS EXPECTED, see {OUT}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
