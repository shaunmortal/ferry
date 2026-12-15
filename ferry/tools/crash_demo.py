#!/usr/bin/env python3
"""Fault isolation on QNX, with a real Linux bug.

Three unmodified Linux drivers serve one I2C bus, each in its own process: si7020 and tsl2561
(IIO) and tmp102 (hwmon). The tsl2561 process runs the IIO core exactly as Linux v6.8 shipped it,
which calls through a NULL pointer when the events/ files of a tsl2561 without an IRQ are read
(fixed upstream in c4ec8dedca96, June 2024). Reading that file kills the tsl2561 process; the other
two keep answering, and a supervisor loop starts tsl2561 again.

    tools/crash_demo.py          after deploy.sh; uses chip states the judge has seen bind
    tools/crash_demo.py --live   the same, for showing it: keeps the stored replay as it is
    tools/crash_demo.py --repeat N   crash tsl2561 N times; counts SLM's restarts and the other
                                 two drivers' readings meanwhile (results/crash-repeat.json)
    tools/crash_demo.py --no-slm N   the same with tsl2561 started without SLM, N times: counts
                                 how often it came back on its own (results/crash-noslm.json)
"""
import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import QNX_DIR, REPO, RESULTS, STATE_SIZE  # noqa: E402

OUT = RESULTS.parent / "crash-demo.json"     # the replay tools/report.py shows
REPEAT_OUT = RESULTS.parent / "crash-repeat.json"
NOSLM_OUT = RESULTS.parent / "crash-noslm.json"

FRAMES = 14
CRASH_AT = 5
SI7020, TMP102, TSL2561 = 0x40, 0x48, 0x39
TRIGGER = "events/in_intensity_both_thresh_rising_en"


def bound_image(driver, addr, lit=None):
    """the chip image of the first judged state in which the driver bound (and, given lit, in
    which that file read a value above zero)"""
    for r in json.loads((RESULTS / f"{driver}.json").read_text())["results"]:
        value = r["linux"].get(lit, "").removesuffix("\\n") if lit else "1"
        if r.get("probe") == "bound\\n" and value.isdigit() and int(value) > 0:
            return bytearray.fromhex(r["images"][f"{addr:02x}"])
    sys.exit(f"no bound state for {driver}: run tools/judge.py {driver} first")


def frames(driver, addr, mode, change):
    """FRAMES images of the chip, one a second, with change(image, k) applied to each"""
    base = bound_image(driver, addr)
    out = bytearray()
    for k in range(FRAMES):
        img = bytearray(base)
        change(img, k)
        assert len(img) == STATE_SIZE[mode]
        out += img
    return bytes(out)


def si7020_frame(img, k):
    """temperature 21.0 C rising 0.4 C a second, as the word the TEMP_HOLD command returns"""
    raw = round((21.0 + 0.4 * k) * 16384 / 175.72) + 4368
    img[0xe3:0xe5] = (raw << 2).to_bytes(2, "big")


def tmp102_frame(img, k):
    """temperature 35.0 C falling 0.25 C a second, in register 0 (word 0 of the image)"""
    img[0:2] = round((35.0 - 0.25 * k) * 128).to_bytes(2, "big")


def slm_component(name, command, args, ready, after):
    """one SLM component: a driver in its own secpol type, restarted when it dies, ready when
    its first file exists"""
    depend = f'\n    <SLM:depend state="stateless">{after}</SLM:depend>' if after else ""
    return f"""  <SLM:component name="{name}">
    <SLM:command>{command}</SLM:command>
    <SLM:args>{args}</SLM:args>
    <SLM:type>ferry_{name}_t</SLM:type>
    <SLM:envvar>LD_LIBRARY_PATH={QNX_DIR}</SLM:envvar>{depend}
    <SLM:stderr>/dev/null</SLM:stderr>
    <SLM:waitfor wait="pathname" polltime="100:20000">{ready}</SLM:waitfor>
    <SLM:repair>restart</SLM:repair>
  </SLM:component>"""


IIO0, IIO1 = "/sys/bus/iio/devices/iio:device0", "/sys/bus/iio/devices/iio:device1"
HW0 = "/sys/class/hwmon/hwmon0"


def frames_body():
    return f"""k=0
while [ $k -lt {FRAMES} ]; do
  frame $k
  echo "VAL $k $(cat {IIO0}/in_temp_raw 2>&1) | $(cat {HW0}/temp1_input 2>&1) | $(cat {IIO1}/in_illuminance0_input 2>&1)"
  if [ $k -eq {CRASH_AT} ]; then
    echo "BUG cat {IIO1}/{TRIGGER}"
    cat {IIO1}/{TRIGGER} >/dev/null 2>&1
    echo "BUG cat ended with $?"
  fi
  pids
  sleep 1
  k=$((k + 1))
done"""


def repeat_body(n):
    """crash tsl2561 n times, 7 s apart (SLM may restart a component 10 times a minute). After each
    crash, once a second until tsl2561 serves again from a new process (at most 20 s), read
    si7020 and tmp102. Counts only, no timing."""
    return f"""tsl() {{ pidin -F '%a %N' | awk '/ferry-tsl2563/{{print $1}}'; }}
old=$(tsl); n=0; back=0; reads=0; both=0
while [ $n -lt {n} ]; do
  rm -f /var/dumper/ferry-tsl2563-v6.8.core
  cat {IIO1}/{TRIGGER} >/dev/null 2>&1
  n=$((n + 1)); t=0
  while [ $t -lt 20 ]; do
    reads=$((reads + 1))
    a=$(cat {IIO0}/in_temp_raw 2>/dev/null); b=$(cat {HW0}/temp1_input 2>/dev/null)
    [ -n "$a" ] && [ -n "$b" ] && both=$((both + 1))
    new=$(tsl)
    if [ -n "$new" ] && [ "$new" != "$old" ] && cat {IIO1}/in_illuminance0_input >/dev/null 2>&1; then
      back=$((back + 1)); old=$new; break
    fi
    sleep 1; t=$((t + 1))
  done
  sleep 7
done
echo "REPEAT $n $back $both $reads $(grep -c 'terminated by uncaught signal 11' $D/slm.log)"
pids"""


def noslm_body(n):
    """n times: start tsl2561 in its own type as SLM would, but not under SLM; crash it; for 20 s,
    once a second, look for a tsl2561 serving again and read si7020 and tmp102. Counts only."""
    return f"""tsl() {{ pidin -F '%a %N' | awk '/ferry-tsl2563/{{print $1}}'; }}
n=0; back=0; reads=0; both=0; cores=0
while [ $n -lt {n} ]; do
  on -T ferry_tsl2561_t $D/ferry-tsl2563-v6.8 -b /dev/i2c9 -a 0x{TSL2561:02x} -n tsl2561 </dev/null >/dev/null 2>&1 &
  waitfor {IIO1}/name 20 >/dev/null || exit 1
  old=$(tsl)
  rm -f /var/dumper/ferry-tsl2563-v6.8.core
  cat {IIO1}/{TRIGGER} >/dev/null 2>&1
  n=$((n + 1)); t=0
  while [ $t -lt 20 ]; do
    reads=$((reads + 1))
    a=$(cat {IIO0}/in_temp_raw 2>/dev/null); b=$(cat {HW0}/temp1_input 2>/dev/null)
    [ -n "$a" ] && [ -n "$b" ] && both=$((both + 1))
    new=$(tsl)
    if [ -n "$new" ] && [ "$new" != "$old" ] && cat {IIO1}/in_illuminance0_input >/dev/null 2>&1; then
      back=$((back + 1)); break
    fi
    sleep 1; t=$((t + 1))
  done
  [ -f /var/dumper/ferry-tsl2563-v6.8.core ] && cores=$((cores + 1))
done
echo "NOSLM $n $back $both $reads $cores"
pids"""


def qnx_script(body, supervise_tsl=True):
    d = QNX_DIR
    iio0, iio1, hw0 = IIO0, IIO1, HW0
    return f"""D={d}
export LD_LIBRARY_PATH=$D
slay -f slm i2c-ferry ferry-si7020 ferry-tmp102 ferry-tsl2563-v6.8 >/dev/null 2>&1
sleep 1
$D/i2c-ferry -c 0x{SI7020:02x}:byte,0x{TMP102:02x}:word,0x{TSL2561:02x}:byte </dev/null >$D/i2c-ferry.log 2>&1 &
waitfor /dev/ferry/log 5 >/dev/null || exit 1
frame() {{
  dd if=$D/demo-{SI7020:02x}.bin of=/dev/ferry/chip-0x{SI7020:02x} bs=256 skip=$1 count=1 2>/dev/null
  dd if=$D/demo-{TMP102:02x}.bin of=/dev/ferry/chip-0x{TMP102:02x} bs=512 skip=$1 count=1 2>/dev/null
}}
frame 0
dd if=$D/demo-{TSL2561:02x}.bin of=/dev/ferry/chip-0x{TSL2561:02x} bs=256 count=1 2>/dev/null

# the supervisor is QNX's System Launch and Monitor: it starts each driver, in order, and
# restarts one that dies (repair: restart)
cat > $D/ferry-slm.xml <<'XML'
<SLM:system>
{slm_component("si7020", f"{d}/ferry-si7020", f"-b /dev/i2c9 -a 0x{SI7020:02x} -n si7020", f"{iio0}/name", None)}
{slm_component("tsl2561", f"{d}/ferry-tsl2563-v6.8", f"-b /dev/i2c9 -a 0x{TSL2561:02x} -n tsl2561", f"{iio1}/name", "si7020") if supervise_tsl else ""}
{slm_component("tmp102", f"{d}/ferry-tmp102", f"-b /dev/i2c9 -a 0x{TMP102:02x} -n tmp102", f"{hw0}/temp1_input", "tsl2561" if supervise_tsl else "si7020")}
</SLM:system>
XML
$D/slm -R 10/min $D/ferry-slm.xml </dev/null >$D/slm.log 2>&1 &
S=$!
waitfor {hw0}/temp1_input 20 >/dev/null || exit 1
seen=0
pids() {{
  echo "SLM $($D/slmctl "active -v" 2>&1 | tr '\\n' ';')"
  n=$(wc -l < $D/slm.log)
  if [ $n -gt $seen ]; then tail -n +$((seen + 1)) $D/slm.log | sed 's/^/LOG /'; seen=$n; fi
}}
pids
echo "TYPES $(pidin -F '%N %_' | grep ferry- | tr '\\n' ';')"

{body}
kill $S 2>/dev/null
slay -f slm ferry-si7020 ferry-tmp102 ferry-tsl2563-v6.8 i2c-ferry >/dev/null 2>&1
# dumper keeps the crash's core (about 11 MB); the demo needs only SLM's log, and /data is small
rm -f /var/dumper/ferry-tsl2563-v6.8.core
true
"""


SLM_SEEN = {}


def reading(raw, convert):
    """a sysfs reading as text, or None when the file could not be read (the driver was gone)"""
    return convert(int(raw)) if raw.lstrip("-").isdigit() else None


def events(line):
    """the QNX side's lines as events: a frame of readings, what SLM did, what SLM logged, the
    trigger. No timestamps: the demo shows what happened, not how long it took."""
    tag, _, rest = line.partition(" ")
    if tag == "VAL":
        k, _, rest = rest.partition(" ")
        si, tmp, lux = (x.strip() for x in rest.split("|"))
        return [dict(kind="frame", k=int(k),
                     si7020=reading(si, lambda v: f"{(v - 4368) * 175.72 / 16384:.1f} C"),
                     tmp102=reading(tmp, lambda v: f"{v / 1000:.1f} C"),
                     tsl2561=reading(lux, lambda v: f"{v} lux") if lux.isdigit() else None)]
    if tag == "SLM":
        now, out = {}, []
        for entry in filter(None, (e.split() for e in rest.split(";"))):
            if len(entry) >= 5:
                now[entry[0]] = (entry[4], entry[3])        # pid, state
        for name, (pid, state) in now.items():
            was = SLM_SEEN.get(name)
            if was is None:
                out.append(dict(kind="slm", driver=name, text=f"{name} running as pid {pid}"))
            elif was[0] != pid:
                out.append(dict(kind="slm", driver=name, text=f"{name} restarted: pid {was[0]} -> {pid} ({state.lower()})"))
        SLM_SEEN.clear()
        SLM_SEEN.update(now)
        return out
    if tag == "TYPES":      # pidin's secpol type of each driver process
        found = [e.split() for e in rest.split(";") if len(e.split()) == 2]
        return [dict(kind="note", text="secpol: " + ", ".join(f"{p.rsplit('/', 1)[-1]} runs as {t}" for p, t in found))]
    if tag == "LOG":
        return [dict(kind="log", text=rest.removeprefix("slm: "))]
    if tag == "BUG":
        return [dict(kind="bug", text=rest)]
    return [dict(kind="note", text=line)]


def text(ev):
    if ev["kind"] == "frame":
        cell = lambda v, w: (v or "gone").rjust(w)
        return f"  [{ev['k']:2}]  si7020 {cell(ev['si7020'], 7)}   tmp102 {cell(ev['tmp102'], 7)}   tsl2561 {cell(ev['tsl2561'], 8)}"
    prefix = {"slm": "slm: ", "log": "slm log: ", "bug": ">>> ", "note": ""}[ev["kind"]]
    return f"  {prefix}{ev['text']}"


def main():
    images = {SI7020: frames("si7020", SI7020, "byte", si7020_frame),
              TMP102: frames("tmp102", TMP102, "word", tmp102_frame),
              TSL2561: bound_image("tsl2561", TSL2561, "iio/in_illuminance0_input")}
    paths = []
    for addr, data in images.items():
        p = REPO / "ferry" / "linux" / "build" / f"demo-{addr:02x}.bin"
        p.write_bytes(data)
        paths.append(str(p))
    subprocess.run(["scp", "-q", "-i", str(REPO / "env/out/qnxvm_key"), "-o", "StrictHostKeyChecking=no",
                    "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "-P", "2222",
                    *paths, f"root@127.0.0.1:{QNX_DIR}/"], check=True)
    proc = subprocess.Popen([str(REPO / "env/qnx-ssh.sh"), "sh"], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, text=True)
    repeat = int(sys.argv[sys.argv.index("--repeat") + 1]) if "--repeat" in sys.argv else 0
    noslm = int(sys.argv[sys.argv.index("--no-slm") + 1]) if "--no-slm" in sys.argv else 0
    body = noslm_body(noslm) if noslm else repeat_body(repeat) if repeat else frames_body()
    proc.stdin.write(qnx_script(body, supervise_tsl=not noslm))
    proc.stdin.close()
    recorded = []
    for line in proc.stdout:
        line = line.rstrip("\n")
        if line.startswith("REPEAT "):
            n, back, both, reads, logged = map(int, line.split()[1:])
            got = dict(crashes=n, restarted_and_serving=back, slm_logged_signal_11=logged,
                       reads_of_the_other_two=reads, both_answered=both, slm_rate="-R 10/min")
            print(json.dumps(got))
            recorded.append(got)
            continue
        if line.startswith("NOSLM "):
            n, back, both, reads, cores = map(int, line.split()[1:])
            got = dict(crashes=n, crashed_with_core=cores, came_back=back, reads_of_the_other_two=reads,
                       both_answered=both, tsl2561_under_slm=False)
            print(json.dumps(got))
            recorded.append(got)
            continue
        for ev in events(line):
            print(text(ev))
            recorded.append(ev)
    status = proc.wait()
    if repeat or noslm:
        out = NOSLM_OUT if noslm else REPEAT_OUT
        if status == 0 and any("crashes" in r for r in recorded):
            out.write_text(json.dumps(dict(events=recorded), indent=1))
            print(f"\nrecorded to {out}")
        sys.exit(status)
    if status == 0 and "--live" not in sys.argv:
        OUT.write_text(json.dumps(dict(events=recorded), indent=1))
        print(f"\nrecorded to {OUT}")
    sys.exit(status)


if __name__ == "__main__":
    main()
