#!/usr/bin/env python3
"""Ferry's benchmark: how far the judge's verdicts can be trusted.

  self     Linux against itself: the judge's states run on Linux once more and compared with
           the judge's Linux run. What differs is what Linux does not agree with itself on.
  absent   every driver with no chip at its address, on both sides: probe's error paths, and
           the errors its files return.
  mutants  bugs planted in the shim one at a time, each run on QNX against the judge's Linux
           results for the drivers that use the code it breaks: does the judge catch it?
  pace     Linux again, reading the files at another pace (ferry-cat -d): for a driver whose
           cache runs out while its files are read, does Linux then repeat what QNX repeats?
  soak     several drivers at once on one bus, each its own process: parallel readers, then
           each driver killed and restarted again and again. Every read must give what the
           first read gave (and Linux gave), and no process may die but those killed.

Results go to results/ferry-bench/. Correctness only: nothing is timed.
"""
import argparse
import json
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from secpol_gen import secpol_type  # noqa: E402
from judge import (DRIVERS, FERRY, LINUX_BUILD, QNX_DIR, REPO, RESULTS, RunError, compare,  # noqa: E402
                   linux_bug, linux_script, make_states, parse, qnx_script, run, san_sites, to_qnx, ub_both,
                   unload_others, write_states)

OUT = REPO / "results" / "ferry-bench"
LINUX = ["colima", "ssh", "--", "sudo", "sh"]
QNX = [str(REPO / "env/qnx-ssh.sh"), "sh"]
MUTANT_DIR = "/tmp/ferry-mut"
NO_CHIP = "0x08:byte"           # the bus needs a chip; no driver under test lives at 0x08
DRIVER_SRC = FERRY / "third_party" / "linux" / "drivers"
PER_MUTANT = 6                  # drivers each mutant is run against


def stored(name, where=RESULTS):
    """the judge's run of name: (seed, Linux's side per state as (files, log, san), the sanitizer
    sites Linux reported over all states)"""
    d = json.loads((where / f"{name}.json").read_text())
    lx = [(r["linux"], r["linux_bus"], r["san"]["linux"]) for r in d["results"]]
    return d["seed"], lx, {k for x in lx for k in san_sites(x[2])}


def verdict(drv, a, b, lsan):
    """(class, differences) for one state: judge.compare's classes, "undefined" as the judge
    has it, and "incomplete" when b never finished"""
    if b is None:
        return "incomplete", ["run incomplete"]
    diffs, cls = compare(a, b)
    if cls == "differ" and (ub_both(drv, lsan, b[2]) or linux_bug(drv, diffs)):
        cls = "undefined"
    return cls, diffs


def tally(verdicts):
    counts = {}
    for cls, _ in verdicts:
        counts[cls] = counts.get(cls, 0) + 1
    return counts


def save(kind, name, data):
    (OUT / kind).mkdir(parents=True, exist_ok=True)
    (OUT / kind / f"{name}.json").write_text(json.dumps(data, indent=1))


def bench_self(name, n):
    drv = DRIVERS[name]
    seed, lx, lsan = stored(name)
    n = min(n, len(lx))
    states_dir = LINUX_BUILD / "bench"
    write_states(make_states(drv, len(lx), seed), states_dir)
    again = parse(run(LINUX, linux_script(name, drv, n, states_dir)))
    v = [verdict(drv, lx[i], again.get(i), lsan) for i in range(n)]
    save("self", name, dict(driver=name, states=n, counts=tally(v),
                            differ=[dict(state=i, cls=c, diffs=d[:4]) for i, (c, d) in enumerate(v) if c != "same"]))
    return tally(v)


def bench_pace(name, n, ms, write=False):
    drv = {**DRIVERS[name], "cat": f"-d {ms}" + (" -W" if write else "")}
    where = RESULTS.parent / "judge-write" if write else RESULTS
    d = json.loads((where / f"{name}.json").read_text())
    seed, lx, lsan = stored(name, where)
    n = min(n, len(lx))
    qx = [(r["qnx"], r["qnx_bus"], r["san"]["qnx"]) if r.get("qnx") is not None else lx[i] for i, r in enumerate(d["results"])]
    write_states(make_states(drv, len(lx), seed), LINUX_BUILD / "bench")
    paced = parse(run(LINUX, linux_script(name, drv, n, LINUX_BUILD / "bench")))
    as_qnx = [verdict(drv, qx[i], paced.get(i), lsan)[0] for i in range(n)]
    as_linux = [verdict(drv, lx[i], paced.get(i), lsan)[0] for i in range(n)]
    r = dict(driver=name, states=n, pace_ms=ms, judge=tally([(x["cls"], 0) for x in d["results"][:n]]),
             paced_vs_qnx=tally([(c, 0) for c in as_qnx]), paced_vs_linux=tally([(c, 0) for c in as_linux]))
    save("pace", f"{name}-{ms}ms" + ("-write" if write else ""), r)
    return r


def bench_absent(name):
    drv = {**DRIVERS[name], "bus": NO_CHIP}
    with ThreadPoolExecutor(2) as pool:
        lx = pool.submit(run, LINUX, linux_script(name, drv, 1))
        qx = pool.submit(run, QNX, qnx_script(name, drv, 1))
        lx, qx = parse(lx.result()).get(0), parse(qx.result()).get(0)
    if lx is None:
        raise RunError("the Linux side did not finish")
    cls, diffs = verdict(drv, lx, qx, set(san_sites(lx[2])))
    save("absent", name, dict(driver=name, cls=cls, diffs=diffs, probe=lx[0].get("probe"),
                              linux=lx[0], linux_bus=lx[1], qnx=qx[0] if qx else None, qnx_bus=qx[1] if qx else None))
    return cls, lx[0].get("probe", "").strip()


# Each mutant: what a port of the kernel could plausibly get wrong, as one edit to the shim
# (file, the text, what replaces it), and the drivers it is run against (those whose source
# matches the pattern). "control" changes nothing: the same path must find no difference.
MUTANTS = [
    dict(id="control", what="the shim as it is", file=None, old=None, new=None, uses=r"."),
    dict(id="regmap-endian", what="regmap reads 16-bit values in the wrong byte order",
         file="src/regmap.c", old="return map->big_endian ? get_unaligned_be16(buf) : get_unaligned_le16(buf);",
         new="return map->big_endian ? get_unaligned_le16(buf) : get_unaligned_be16(buf);", uses=r"\.val_bits\s*=\s*16"),
    dict(id="regmap-update-always-writes", what="regmap_update_bits writes even when the value does not change",
         file="src/regmap.c", old="if (force || tmp != orig) {", new="if (1) {",
         uses=r"regmap_update_bits|regmap_set_bits|regmap_clear_bits|regmap_write_bits|regmap_field_"),
    dict(id="regmap-volatile-cached", what="regmap serves volatile registers from its cache",
         file="src/regmap.c", old="if (map->cfg.cache_type == REGCACHE_NONE || regmap_volatile(map, reg))\n        return -EINVAL;",
         new="if (map->cfg.cache_type == REGCACHE_NONE)\n        return -EINVAL;", uses=r"volatile_reg|volatile_table"),
    dict(id="smbus-word-byte-order", what="SMBus read word returns its bytes swapped",
         file="src/i2c.c", old="data->word = msgbuf1[0] | (msgbuf1[1] << 8);",
         new="data->word = msgbuf1[1] | (msgbuf1[0] << 8);", uses=r"i2c_smbus_read_word"),
    dict(id="smbus-block-short", what="SMBus I2C block read copies one byte too few",
         file="src/i2c.c", old="memcpy(data->block + 1, msg[1].buf, data->block[0]);",
         new="memcpy(data->block + 1, msg[1].buf, data->block[0] - 1);", uses=r"i2c_smbus_read_i2c_block_data"),
    dict(id="iio-negative-micro", what="IIO prints negative INT_PLUS_MICRO values without their sign handling",
         file="src/iio.c", old='if (vals[1] < 0)\n\t\t\treturn sysfs_emit_at(buf, offset, "-%d.%06u%s",',
         new='if (0)\n\t\t\treturn sysfs_emit_at(buf, offset, "-%d.%06u%s",', uses=r"IIO_VAL_INT_PLUS_MICRO\b"),
    dict(id="iio-fraction-negative-zero", what="IIO prints a FRACTIONAL value between -1 and 0 without its minus sign",
         file="src/iio.c", old="if ((tmp2 < 0) && (tmp0 == 0))", new="if (0)", uses=r"IIO_VAL_FRACTIONAL\b"),
    dict(id="sign-extend-off-by-one", what="sign_extend32 takes the sign from the wrong bit",
         file="include/ferry/kernel.h", old="u8 shift = 31 - index;", new="u8 shift = 30 - index;", uses=r"sign_extend32"),
    dict(id="div-round-closest-truncates", what="DIV_ROUND_CLOSEST truncates instead of rounding",
         file="include/ferry/kernel.h", old="(((__x) + ((__d) / 2)) / (__d)) : (((__x) - ((__d) / 2)) / (__d)); })",
         new="((__x) / (__d)) : ((__x) / (__d)); })", uses=r"DIV_ROUND_CLOSEST\("),
    dict(id="hwmon-ignores-is-visible", what="hwmon shows attributes the driver's is_visible hides",
         file="src/hwmon.c", old="mode = ops->is_visible(drvdata, type, attr, index);",
         new="mode = ops->is_visible(drvdata, type, attr, index) ? : 0444;", uses=r"hwmon_device_register_with_info"),
    dict(id="pm-no-parent-resume", what="registering an IIO device does not resume its parent (a bug Ferry had)",
         file="src/iio.c", old="        pm_runtime_get_sync(indio_dev->dev.parent);\n        pm_runtime_put(indio_dev->dev.parent);\n",
         new="", uses=r"pm_runtime_enable|devm_pm_runtime_enable", where="iio"),
    dict(id="pm-autosuspend-at-once", what="runtime PM suspends at once, ignoring the autosuspend delay",
         file="src/pm.c", old="expires = dev->power.last_busy + (u64)dev->power.autosuspend_delay * NSEC_PER_MSEC;",
         new="expires = dev->power.last_busy;", uses=r"pm_runtime_use_autosuspend"),
    dict(id="msleep-returns-at-once", what="msleep does not sleep",
         file="src/base.c", old="void msleep(unsigned int msecs) { ferry_sleep_us((unsigned long)msecs * 1000); }",
         new="void msleep(unsigned int msecs) { (void)msecs; }", uses=r"\bmsleep\("),
    dict(id="kstrto-rejects-newline", what="kstrto* refuses the newline echo leaves on a value",
         file="src/base.c", old="\tif (*s == '\\n')\n\t\ts++;\n\tif (*s)\n\t\treturn -EINVAL;\n\t*res = _res;",
         new="\tif (*s)\n\t\treturn -EINVAL;\n\t*res = _res;", uses=r"kstrto"),
]


# the control again, each driver started in its own restricted type (ferry/secpol, enforce.sh first)
SECPOL_RUN = dict(id="own-type", what="the shim as it is, each driver confined to its own secpol type",
                  file=None, old=None, new=None, uses=r".", secpol=True)


def sources(drv):
    """the driver's source files: one, or for a driver of several files (bmp280) each <file>-*.c"""
    return sorted(DRIVER_SRC.glob(f"**/{drv['file']}.c")) or sorted(DRIVER_SRC.glob(f"**/{drv['file']}-*.c"))


def targets(m, most=PER_MUTANT):
    """the drivers m runs against: one chip per driver source that matches m["uses"], spread over
    the alphabet, at most most (None: all of them)"""
    seen, names = set(), []
    for name in sorted(DRIVERS):
        drv = DRIVERS[name]
        if drv["file"] in seen:
            continue
        srcs = sources(drv)
        if m.get("where") and f"/{m['where']}/" not in str(srcs[0]):
            continue
        if re.search(m["uses"], "".join(f.read_text() for f in srcs)):
            seen.add(drv["file"])
            names.append(name)
    if most is None:
        return names
    step = max(1, len(names) // most)
    return names[::step][:most]


def build(m, names, extra=()):
    """the shim with m planted, the drivers of names built against it (and the programs in extra,
    such as tools/kunit.py's), copied to MUTANT_DIR on QNX"""
    dst = FERRY / "shim-mutant"
    shutil.rmtree(dst, ignore_errors=True)
    shutil.copytree(FERRY / "shim", dst, ignore=shutil.ignore_patterns("build"))
    if m["file"]:
        f = dst / m["file"]
        text = f.read_text()
        if text.count(m["old"]) != 1:
            raise RunError(f"{m['id']}: the text to change is not in {m['file']} exactly once")
        f.write_text(text.replace(m["old"], m["new"]))
    exes = sorted({f"ferry-{DRIVERS[n]['file']}" for n in names} | set(extra))
    subprocess.run([str(REPO / "env/run.sh"), "ferry/tools/mutant-build.sh", *exes], check=True)
    run(QNX, f"rm -rf {MUTANT_DIR}; sync; mkdir -p {MUTANT_DIR}\n")      # QNX frees deleted blocks at sync
    to_qnx([dst / "target" / e for e in exes], MUTANT_DIR)


def clean(path):
    return all(r.get("cls") != "differ" or r.get("undefined") for r in json.loads(path.read_text())["results"])


def bench_mutant(m, n, every=False, write=False, new=False, only=()):
    """every: run m against every driver that uses the code it breaks; write: with the judge's
    write-back pass, against its results/judge-write; new: only the drivers m's saved result lacks,
    added to it; only: just these drivers, replacing their saved results. m["secpol"]: start each
    driver in its own secpol type (SECPOL_RUN)"""
    kind = "secpol" if m.get("secpol") else "mutants"
    names = targets(m, None if every else PER_MUTANT)
    saved = OUT / kind / f"{m['id']}.json"
    old = json.loads(saved.read_text())["drivers"] if (new or only) and saved.exists() else {}
    names = [x for x in names if x in only] if only else [x for x in names if x not in old]
    where = RESULTS.parent / "judge-write" if write else RESULTS
    # a driver whose own judge run has an unexplained difference (lm63 with the write-back pass: its
    # writes depend on when its cache runs out) cannot tell a planted bug from that
    names = [x for x in names if (where / f"{x}.json").exists() and clean(where / f"{x}.json")]
    if m["file"] and names:     # the control runs the drivers installed in /tmp/ferry, built from the same shim
        build(m, names)
    per = {}
    for name in names:
        drv = DRIVERS[name]
        seed, lx, lsan = stored(name, where)
        k = min(n, len(lx))
        to_qnx(write_states(make_states(drv, len(lx), seed), LINUX_BUILD / "bench-qnx"))
        run_drv = {**drv, "cat": "-W"} if write else drv
        exe = f"{MUTANT_DIR}/ferry-{drv['file']}" if m["file"] else None
        typ = secpol_type(name) if m.get("secpol") else None
        qx = parse(run(QNX, qnx_script(name, run_drv, k, exe=exe, typ=typ)))
        v = [verdict(drv, lx[i], qx.get(i), lsan) for i in range(k)]
        first = next(((i, d) for i, (c, d) in enumerate(v) if c in ("differ", "incomplete")), None)
        per[name] = dict(counts=tally(v), first=dict(state=first[0], diffs=first[1][:3]) if first else None)
        print(f"  {name}: {tally(v)}" + (f"  first at state {first[0]}: {first[1][0][:150]}" if first else ""), flush=True)
    per = {**old, **per}
    caught = sorted(x for x, r in per.items() if r["first"])
    out = dict(id=m["id"], what=m["what"], states=n, every=every, write=write, drivers=per, caught_by=caught)
    save(kind, m["id"], out)
    return out


SOAK_DRIVERS = 6
SOAK_READERS = 4
SOAK_PASSES = 25
SOAK_RESTARTS = 10


def soak_pick():
    """drivers the judge found identical in every state, one per address, alternating IIO and
    hwmon, with no second chip"""
    picked, addrs = [], set()
    for kind in ("iio/", "hwmon/") * SOAK_DRIVERS:
        for name in sorted(DRIVERS):
            drv = DRIVERS[name]
            if len(picked) == SOAK_DRIVERS or name in picked or drv["addr"] in addrs or drv.get("more"):
                continue
            d = json.loads((RESULTS / f"{name}.json").read_text())
            r0 = d["results"][0]
            if d["same"] != d["states"] or not r0.get("probe", "").startswith("bound") or \
                    not any(k.startswith(kind) for k in r0["linux"]):
                continue
            picked.append(name)
            addrs.add(drv["addr"])
            break
    return picked


def soak_load(d, k):
    """the shell that runs SOAK_READERS readers at once, each reading every driver's files
    SOAK_PASSES times into $d/r<reader>-<driver>, and then prints what they read"""
    return "\n".join([
        "echo '--- load'",
        "reader() { p=0; while [ $p -lt " + str(SOAK_PASSES) + " ]; do",
        *[f"  {d}/ferry-cat $A{i} >> {d}/r$1-{i}" for i in range(k)],
        "  p=$((p+1)); done; }",
        f"rm -f {d}/r[0-9]*-[0-9]*", "R=", *[f"reader {r} & R=\"$R $!\"" for r in range(SOAK_READERS)], "wait $R",
        *[f"sed 's/^/R {r} {i} /' {d}/r{r}-{i}" for r in range(SOAK_READERS) for i in range(k)]])


def soak_restarts(d, k, stop, start):
    """each driver stopped and started SOAK_RESTARTS times, its files read after each start"""
    return "\n".join(["echo '--- restarts'"] + [
        f"c=0; while [ $c -lt {SOAK_RESTARTS} ]; do {stop(i)}; start{i}; {d}/ferry-cat $A{i} | sed 's/^/S {i} /'; c=$((c+1)); done"
        for i in range(k)])


def soak_qnx(names, expect):
    """expect: per driver, (label, its name file's text): how the script finds its directory"""
    d = QNX_DIR
    exes = " ".join("ferry-" + DRIVERS[n]["file"] for n in names)
    chips = ",".join(f"0x{DRIVERS[n]['addr']:02x}:{DRIVERS[n]['mode']}" for n in names)
    lines = [f"export LD_LIBRARY_PATH={d}", f"slay -f i2c-ferry {exes} >/dev/null 2>&1", "sleep 1",
             f"{d}/i2c-ferry -c {chips} </dev/null >{d}/i2c-ferry.log 2>&1 &", "waitfor /dev/ferry/log 5 >/dev/null || exit 1"]
    for i, n in enumerate(names):
        drv = DRIVERS[n]
        label, want = expect[n]
        where = "/sys/bus/iio/devices/iio:device*" if label == "iio" else "/sys/class/hwmon/hwmon*"
        lines += [f"dd if={d}/states-{drv['addr']:02x}.bin of=/dev/ferry/chip-0x{drv['addr']:02x} bs={512 if drv['mode'] == 'word' else 256} count=1 2>/dev/null",
                  f"start{i}() {{ rm -f {d}/probe{i}; {d}/ferry-{drv['file']} -b /dev/i2c9 -a 0x{drv['addr']:02x} -n {n} -o {d}/probe{i} 2>>{d}/err{i} & P{i}=$!; "
                  f"waitfor {d}/probe{i} 30 >/dev/null; sleep {max(1, -(-drv['settle_ms'] // 1000))}; "
                  f"A{i}=; for x in {where}; do [ \"$(cat $x/name 2>/dev/null)\" = '{want}' ] && A{i}={label}=$x; done; }}",
                  f"rm -f {d}/err{i}; start{i}", f"{d}/ferry-cat $A{i} | sed 's/^/B {i} /'"]
    k = len(names)
    lines += [soak_load(d, k)]
    lines += [f"kill -0 $P{i} 2>/dev/null || echo \"DEAD {i}\"" for i in range(k)]
    lines += [soak_restarts(d, k, lambda i: f"kill $P{i}; wait $P{i} 2>/dev/null", None)]
    lines += [f"echo \"SAN {i} $(grep -c 'runtime error' {d}/err{i})\"" for i in range(k)]
    lines += [f"slay -f i2c-ferry {exes} >/dev/null 2>&1", "true"]
    return "\n".join(lines) + "\n"


def soak_linux(names):
    """the same load on Linux, the drivers as modules on ferry_i2c: what changes there under
    parallel readers is what the drivers do, not what Ferry does"""
    d = LINUX_BUILD / "bench"
    chips = ",".join(f"0x{DRIVERS[n]['addr']:02x}:{DRIVERS[n]['mode']}" for n in names)
    lines = ["set -u", "dmesg -C", "rmmod ferry_i2c 2>/dev/null", f"insmod {LINUX_BUILD}/ferry_i2c.ko chips={chips} || exit 1",
             "F=/sys/kernel/debug/ferry", "B=$(cat $F/bus)"]
    for i, n in enumerate(names):
        drv = DRIVERS[n]
        a = drv["addr"]
        lines += [f"rmmod {drv['file']} 2>/dev/null",
                  f"for m in $(modinfo -F depends {LINUX_BUILD}/drivers/{drv['file']}.ko | tr , ' '); do modprobe $m || exit 1; done",
                  f"insmod {LINUX_BUILD}/drivers/{drv['file']}.ko || exit 1",
                  unload_others(n, drv),
                  f"dd if={d}/soak-{a:02x}.bin of=$F/chip-0x{a:02x} bs={512 if drv['mode'] == 'word' else 256} count=1 2>/dev/null",
                  f"start{i}() {{ echo {n} 0x{a:02x} > /sys/bus/i2c/devices/i2c-$B/new_device; C=/sys/bus/i2c/devices/$B-{a:04x}; "
                  f"sleep {max(1, -(-drv['settle_ms'] // 1000))}; A{i}=; for x in $C/iio:device* $C/hwmon/hwmon*; do [ -d $x ] && case $x in *iio*) A{i}=iio=$x;; *) A{i}=hwmon=$x;; esac; done; }}",
                  f"start{i}", f"{LINUX_BUILD}/ferry-cat $A{i} | sed 's/^/B {i} /'"]
    k = len(names)
    lines += [soak_load(str(d), k).replace(f"{d}/ferry-cat", f"{LINUX_BUILD}/ferry-cat")]
    lines += [soak_restarts(str(d), k, lambda i: f"echo 0x{DRIVERS[names[i]]['addr']:02x} > /sys/bus/i2c/devices/i2c-$B/delete_device", None)
              .replace(f"{d}/ferry-cat", f"{LINUX_BUILD}/ferry-cat")]
    lines += [f"echo 0x{DRIVERS[n]['addr']:02x} > /sys/bus/i2c/devices/i2c-$B/delete_device" for n in names]
    lines += ["echo \"SAN 0 $(dmesg | grep -c 'UBSAN:')\"", "true"]
    return "\n".join(lines) + "\n"


def soak_parse(out):
    """{base: {driver: {file: text}}, reads: [(driver, file, text)], restarts: [...], dead, san}"""
    r = dict(base={}, reads=[], restarts=[], dead=[], san=0)
    for line in out.splitlines():
        tag, _, rest = line.partition(" ")
        if tag == "B":
            i, _, kv = rest.partition(" ")
            k, _, v = kv.partition("\t")
            r["base"].setdefault(int(i), {})[k] = v
        elif tag in ("R", "S"):
            parts = rest.split(" ", 2) if tag == "R" else [None] + rest.split(" ", 1)
            k, _, v = parts[-1].partition("\t")
            (r["reads"] if tag == "R" else r["restarts"]).append((int(parts[1]), k, v))
        elif tag == "DEAD":
            r["dead"].append(int(rest))
        elif tag == "SAN":
            r["san"] += int(rest.split()[1])
    return r


def soak_tally(names, r):
    """what each side's reads gave that its first read did not, by driver and file"""
    def changed(rows):
        out = {}
        for i, k, v in rows:
            if r["base"].get(i, {}).get(k) != v:
                key = f"{names[i]}: {k}"
                out[key] = out.get(key, 0) + 1
        return out
    return dict(reads=len(r["reads"]), changed=changed(r["reads"]), restart_reads=len(r["restarts"]),
                changed_after_restart=changed(r["restarts"]), died=[names[i] for i in r["dead"]], sanitizer=r["san"])


def bench_soak(names):
    names = names or soak_pick()
    expect, linux = {}, {}
    for n in names:
        seed, lx, _ = stored(n)
        files = lx[0][0]
        label = "iio" if any(k.startswith("iio/") for k in files) else "hwmon"
        expect[n] = (label, files[f"{label}/name"].replace("\\n", ""))
        linux[n] = {k: v for k, v in files.items() if k.startswith(label + "/")}
        states = make_states(DRIVERS[n], len(lx), seed)
        to_qnx(write_states(states, LINUX_BUILD / "bench-qnx"))
        (LINUX_BUILD / "bench").mkdir(parents=True, exist_ok=True)
        for addr, images in states.items():
            (LINUX_BUILD / "bench" / f"soak-{addr:02x}.bin").write_bytes(images[0])
    with ThreadPoolExecutor(2) as pool:
        q = pool.submit(run, QNX, soak_qnx(names, expect))
        lx = pool.submit(run, LINUX, soak_linux(names))
        q, lx = soak_parse(q.result()), soak_parse(lx.result())
    report = dict(drivers=names, readers=SOAK_READERS, passes=SOAK_PASSES, restarts=SOAK_RESTARTS,
                  first_read_as_linux={n: q["base"].get(i) == linux[n] for i, n in enumerate(names)},
                  qnx=soak_tally(names, q), linux=soak_tally(names, lx))
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "soak.json").write_text(json.dumps(report, indent=1))
    return report


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kind", choices=["self", "absent", "mutants", "secpol", "soak", "pace"])
    ap.add_argument("--ms", type=int, default=5, help="pace: the pause before each file")
    ap.add_argument("--every", action="store_true", help="mutants: every driver that uses the code, not %d" % PER_MUTANT)
    ap.add_argument("--write", action="store_true", help="mutants, pace: with the write-back pass (results/judge-write)")
    ap.add_argument("--new", action="store_true", help="mutants: only the drivers a saved result lacks, added to it")
    ap.add_argument("names", nargs="*", help="drivers (self, absent, secpol) or mutant ids (mutants); all by default")
    ap.add_argument("-n", type=int, default=50, help="states per driver (self, mutants)")
    args = ap.parse_args()
    if args.kind == "soak":
        r = bench_soak(args.names)
        print(json.dumps(r, indent=1))
        return
    if args.kind in ("mutants", "secpol"):
        todo = [SECPOL_RUN] if args.kind == "secpol" else [m for m in MUTANTS if not args.names or m["id"] in args.names]
        for m in todo:
            print(f"{m['id']}: {m['what']}", flush=True)
            try:
                r = bench_mutant(m, args.n, args.every, args.write, args.new,
                                 only=tuple(args.names) if args.kind == "secpol" else ())
                print(f"  -> {'caught by ' + ', '.join(r['caught_by']) if r['caught_by'] else 'not caught'}", flush=True)
            except (RunError, subprocess.CalledProcessError) as e:
                print(f"  -> not run: {e}", flush=True)
        return
    for name in args.names or list(DRIVERS):
        try:
            r = (bench_self(name, args.n) if args.kind == "self" else bench_absent(name) if args.kind == "absent"
                 else bench_pace(name, args.n, args.ms, args.write))
            print(f"{name}: {r}", flush=True)
        except RunError as e:
            print(f"{name}: not run: {e}", flush=True)


if __name__ == "__main__":
    main()
