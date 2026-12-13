#!/usr/bin/env python3
"""report: the judge's results (results/judge/*.json) as one self-contained web page,
results/ferry-report.html: every driver, its states, and for a state the files and the bus,
Linux and QNX side by side.

    tools/report.py             write results/ferry-report.html
"""
import ast
import difflib
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import MUTANTS  # noqa: E402
from judge import DRIVERS, RESULTS, transactions  # noqa: E402

OUT = RESULTS.parent / "ferry-report.html"
CRASH = RESULTS.parent / "crash-demo.json"     # tools/crash_demo.py's recording, if there is one
BENCH = RESULTS.parent / "ferry-bench"         # tools/bench.py's results, if there are any
REACH = RESULTS.parent / "ferry-reach.json"     # tools/reach.py's: which v6.8 drivers build against the shim
DDK = RESULTS.parent / "ddk-demo.json"          # tools/ddk_demo.py's: bmp280 on a second DDK bus
SECPOL = RESULTS.parent / "secpol-demo.json"    # tools/secpol_demo.py's: restricted driver types, enforced
PRIO = RESULTS.parent / "prio-demo.json"        # tools/prio_demo.py's: priority inheritance through a driver
SENSORS = RESULTS.parent / "sensors-demo.json"  # tools/sensors_demo.py's: one application on both systems
KUNIT = RESULTS.parent / "kunit.json"  # tools/kunit.py's: Linux's own unit tests on QNX
MODTESTS = RESULTS.parent / "module-tests.json"  # tools/modtests.py's: the hwmon maintainer's tests
SHOWN = 12                      # states embedded per driver: every one that is not identical first

FINDINGS = [
    dict(kind="bug", title="tmp006, tmp007: out-of-bounds read into sysfs",
         text="sampling_frequency indexes a 5-row table with a 3-bit chip field. Linux UBSAN and QNX UBSAN "
              "report it at the same line. Still in torvalds/master; the IIO maintainer applied both fixes on 13 Dec 2026.", driver="tmp006", status="fixes applied by the IIO maintainer, 13 Dec 2026", sent="https://lore.kernel.org/all/20261211202328.70660-1-ayushkumar2.0ds@gmail.com/", cls="undefined"),
    dict(kind="bug", title="tsl2583: device registered before its defaults",
         text="Registering the IIO device resumes the chip through the driver core before probe loads its "
              "defaults: the first power-on writes ATIME 0xff. Both sides show it on the bus.",
         driver="tsl2580", status="fix applied by the IIO maintainer, 13 Dec 2026", sent="https://lore.kernel.org/all/20261211202731.72090-1-ayushkumar2.0ds@gmail.com/", cls="same"),
    dict(kind="bug", title="adm1029: fan1_min reads past the end of its data",
         text="fan1_min and fan2_min share fan1_input's show() with index 2 and 3, which also index "
              "fan_div[2], a 2-entry array and the struct's last member: every read on any chip reads past "
              "the struct. Linux UBSAN and QNX UBSAN report it at the same line. Still in torvalds/master.",
         driver="adm1029", sent="https://lore.kernel.org/all/20261211202751.72157-1-ayushkumar2.0ds@gmail.com/", status="fix applied by the hwmon maintainer, 12 Dec 2026", cls="same"),
    dict(kind="bug", title="ads1100: unbalanced regulator disable at unbind",
         text="At unbind, turning autosuspend off suspends the device, which disables vdd, and the devm "
              "action then disables it again, on every unbind: Linux warns \"unbalanced disables\". Seen on Linux only: the "
              "shim's regulators keep no count. Still in torvalds/master.", driver="ads1100", sent="https://lore.kernel.org/all/20261213033613.14295-1-ayushkumar2.0ds@gmail.com/", status="v2 sent upstream, 13 Dec 2026", cls="same"),
    dict(kind="bug", title="isl29501, w83773g, lm25066: shifts by a chip value",
         text="isl29501 shifts by REG_PHASE_EXP, w83773g shifts 16000 by its conversion-rate register and lm25066 1 by SAMPLES_FOR_AVG, "
              "unchecked: a value of 32 or more (161, 189 in random states) is undefined. Only a chip "
              "that returns such a value triggers it. Both UBSANs agree. Still in torvalds/master.",
         driver="w83773g", cls="same"),
    dict(kind="bug", title="lm93: prochot_interval reads past its table",
         text="A 4-bit register field indexes a 10-entry table: chip values 10 to 15 read kernel memory into "
              "sysfs (Linux printed 1685091679). temp3_auto_pwm_min also reads row 2 of a 2-row array. Both "
              "UBSANs report both. Still in torvalds/master; the hwmon maintainer applied the interval fix on 12 Dec 2026.", driver="lm93", sent="https://lore.kernel.org/all/20261211202757.72180-1-ayushkumar2.0ds@gmail.com/", status="fix applied by the hwmon maintainer, 12 Dec 2026", cls="undefined"),
    dict(kind="bug", title="hmc5843: sampling_frequency reads past its table",
         text="read_raw() shifts all of CONFIG_REG_A right by 2, the rate bits unmasked: with any of bits 7 to 5 set, "
              "the index passes the 7-row table, through a pointer UBSAN cannot bound, and Linux and QNX print different "
              "memory. All 41 differing states have such a value, and none of the 9 identical ones. Since 2014. Still in torvalds/master; "
              "our fix duplicated another one posted the same week.",
         driver="hmc5843", sent="https://lore.kernel.org/all/20261211202737.72111-1-ayushkumar2.0ds@gmail.com/", cls="undefined"),
    dict(kind="bug", title="adxl313: sampling_frequency reads before its table",
         text="The 4-bit rate field of BW_RATE, minus 6, indexes a 10-row table: a rate code of 0 to 5 reads before it. "
              "Only a chip that returns such a code triggers it. Both UBSANs report it at the same line. Still in torvalds/master; "
              "our fix duplicated one by Lee Jones already in the IIO tree.",
         driver="adxl313", sent="https://lore.kernel.org/all/20261211202743.72134-1-ayushkumar2.0ds@gmail.com/", cls="undefined"),
    dict(kind="fixed", title="lm87: vrm reads the I2C client as driver data",
         text="vrm_show() takes the hwmon device's drvdata, the I2C client, as struct lm87_data and prints a "
              "byte of it: 255 on Linux, 0 under Ferry. Fixed upstream after v6.8 (5b51ff0887b9).",
         driver="lm87", cls="undefined"),
    dict(kind="fixed", title="dps310: a negative temperature read as an error",
         text="read() fails with a value above MAX_ERRNO. Fixed upstream after v6.8 (9dd6b32e76ff).",
         driver="dps310", cls="finding"),
    dict(kind="fixed", title="IIO core: NULL callback (tsl2561, no IRQ)",
         text="A kernel oops on Linux v6.8. Under Ferry one process dies and QNX's SLM restarts it "
              "(tools/crash_demo.py). Fixed upstream in c4ec8dedca96.", driver="tsl2561", cls=None),
    dict(kind="ferry", title="Ferry's clamp(): lo > hi",
         text="Found by the write-back judge: stts751 clamps a new minimum to its cached maximum, which can be "
              "lower. The kernel's __clamp() then gives the minimum, the shim's min(max()) gave the maximum, and "
              "a different byte went to the chip. The shim now has the kernel's macro.", driver="stts751", cls=None),
    dict(kind="ferry", title="Ferry's IIO core: no parent resume at registration",
         text="Found by the judge on tsl2580's bus log: Linux's driver core resumes the parent device when the IIO "
              "device is added. The shim now does too; the planted-bug benchmark puts the old code back and "
              "the judge catches it.", driver="tsl2580", cls="same"),
    dict(kind="ferry", title="Ferry's IIO core: negative LOG2 values rounded down",
         text="Found by Linux's own KUnit test for the IIO core, run on QNX (tools/kunit.py), not by the judge: "
              "the shim shifted a negative IIO_VAL_FRACTIONAL_LOG2 value with >>, towards minus infinity, where "
              "Linux's shift_right() goes towards zero (-0.120117188 for -0.120117187). The shim now has Linux's macro.",
         driver=None, cls=None),
    dict(kind="ferry", title="Ferry's probe status file: read half-written",
         text="Found by the write-back judge: once in 950 states, QNX's probe result for tmp108 was empty. The "
              "driver process wrote its status file in place while ferry-cat was waiting to read it. It is now "
              "written under another name and renamed.", driver="tmp108", cls=None),
    dict(kind="qnx", title="QNX I2C framework: zero-length writes",
         text="A zero-length DCMD_I2C_SEND returns EOK but never reaches the bus driver. hih6130's measurement "
              "request is such a write.", driver="hih6130", cls="zero-length"),
]


def state_class(r):
    if r.get("undefined"):
        return "undefined"
    if r.get("cls"):
        return r["cls"]
    return "same" if r["same"] else "timing" if r.get("timing") else "differ"


def bus_rows(linux, qnx):
    """[linux, qnx] rows of transactions, aligned; a side is None where it has nothing there"""
    a, b = transactions(linux), transactions(qnx)
    rows = []
    for op, i1, i2, j1, j2 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if op == "equal":
            rows += [[x, x] for x in a[i1:i2]]
        else:
            left, right = a[i1:i2], b[j1:j2]
            rows += [[left[k] if k < len(left) else None, right[k] if k < len(right) else None]
                     for k in range(max(len(left), len(right)))]
    return rows


def qnx_side(r):
    """(files, bus) as QNX had them; results from before the judge kept QNX's side in full are
    rebuilt from their diff lines, and a bus that only a count survives of is None"""
    linux, linux_bus = r.get("linux") or {}, r.get("linux_bus") or []
    if r.get("qnx") is not None:
        return r["qnx"], r["qnx_bus"]
    if r["same"]:
        return linux, linux_bus
    files, bus = dict(linux), linux_bus
    for d in r.get("diffs", []):
        m = re.fullmatch(r"(\S+): linux (.*) qnx (.*)", d)
        if d.startswith("bus: linux ["):
            bus = ast.literal_eval(d[d.index(" qnx [") + 5:])
        elif d.startswith("bus: "):
            bus = None
        elif m:
            files[m[1]] = None if m[3] == "'(absent)'" else ast.literal_eval(m[3])
    return files, bus


def state_view(r):
    linux, linux_bus = r.get("linux") or {}, r.get("linux_bus") or []
    qnx, qnx_bus = qnx_side(r)
    files = [[label, linux.get(label), qnx.get(label)] for label in sorted(set(linux) | set(qnx))]
    return dict(state=r["state"], cls=state_class(r), files=files, ub=r.get("ub", []),
                findings=r.get("findings", []),
                note=next((d for d in r.get("diffs", []) if d.startswith("bus: the same")), ""),
                bus=bus_rows(linux_bus, qnx_bus) if qnx_bus is not None else None)


def driver_view(j):
    name, results = j["driver"], j["results"]
    classes = [state_class(r) for r in results]
    order = sorted(results, key=lambda r: (state_class(r) == "same", r["state"]))[:SHOWN]
    counts = {c: classes.count(c) for c in ("same", "timing", "undefined", "zero-length", "differ")}
    drv = DRIVERS.get(name, {})
    return dict(name=name, file=drv.get("file", name), addr=f"0x{drv.get('addr', 0):02x}", mode=drv.get("mode", ""),
                states=j["states"], bound=sum(r.get("probe") == "bound\\n" for r in results), counts=counts,
                classes=classes, shown=[state_view(r) for r in sorted(order, key=lambda r: r["state"])],
                ub=sorted({u for r in results for u in r.get("ub", [])}),
                findings=sorted({f for r in results for f in r.get("findings", [])}))


def bench_view():
    """tools/bench.py's results, summed up for the page; None before it has run"""
    def load(kind):
        return [json.loads(f.read_text()) for f in sorted((BENCH / kind).glob("*.json"))]
    selfr, absent, mutants = load("self"), load("absent"), load("mutants")
    if not (selfr or absent or mutants):
        return None
    counts = {}
    for r in selfr:
        for k, v in r["counts"].items():
            counts[k] = counts.get(k, 0) + v
    order = [m["id"] for m in MUTANTS]
    mutants.sort(key=lambda m: order.index(m["id"]) if m["id"] in order else len(order))
    soak = BENCH / "soak.json"
    write = [json.loads(f.read_text()) for f in sorted((RESULTS.parent / "judge-write").glob("*.json"))]
    wcls = [(j["driver"], "undefined" if r.get("undefined") else r.get("cls", "differ")) for j in write for r in j["results"]]
    wcounts = {c: sum(x == c for _, x in wcls) for c in sorted({x for _, x in wcls})}
    writes = sum(k.startswith("write/") for j in write for r in j["results"] for k in (r.get("linux") or {}))
    return dict(write=dict(drivers=len(write), counts=wcounts, writes=writes,
                           differ=sorted({d for d, x in wcls if x == "differ"})),self=dict(drivers=len(selfr), counts=counts,
                          not_same=sorted(r["driver"] for r in selfr if set(r["counts"]) != {"same"})),
                absent=dict(drivers=len(absent), agree=sum(a["cls"] in ("same", "timing") for a in absent),
                            bound=sum((a.get("probe") or "").startswith("bound") for a in absent)),
                mutants=[dict(id=m["id"], what=m["what"], drivers=list(m["drivers"]), caught_by=m["caught_by"],
                              first=next(((x, r["first"]) for x, r in m["drivers"].items() if r["first"]), None))
                         for m in mutants],
                soak=json.loads(soak.read_text()) if soak.exists() else None,
                reach=json.loads(REACH.read_text())["counts"] if REACH.exists() else None,
                sensors=json.loads(SENSORS.read_text()) if SENSORS.exists() else None,
                ddk=json.loads(DDK.read_text()) if DDK.exists() else None,
                prio=({k: v for k, v in json.loads(PRIO.read_text()).items() if k != "phases"}
                      if PRIO.exists() else None),
                secpol=json.loads(SECPOL.read_text()) if SECPOL.exists() else None,
                modtests=modtests(),
                kunit=json.loads(KUNIT.read_text()) if KUNIT.exists() else None,
                own_type=own_type(load("secpol")))


def modtests():
    """tools/modtests.py: per case, whether QNX served Linux's files and how many of the script's
    checks each side passes; and the reasons the failing ones fail"""
    if not MODTESTS.exists():
        return None
    ran = [c for c in json.loads(MODTESTS.read_text())["cases"] if c.get("ran")]
    reasons = {}
    for c in ran:
        for r in c["reasons"].values():
            reasons[r] = reasons.get(r, 0) + 1
    return dict(cases=[dict(script=c["script"], chip=c["chip"], cls=c["cls"], explained=bool(c["explained"]),
                            checked=c["checked"], linux=c["checked"] - len(c["linux_fails"]),
                            qnx=c["checked"] - len(c["qnx_fails"])) for c in ran],
                reasons=sorted(reasons.items(), key=lambda x: -x[1]))


def own_type(runs):
    """bench.py secpol: the shim as it is, each driver started in its own restricted secpol type"""
    if not runs:
        return None
    per = runs[0]["drivers"]
    counts = {}
    for r in per.values():
        for k, v in r["counts"].items():
            counts[k] = counts.get(k, 0) + v
    return dict(drivers=len(per), counts=counts, differ=runs[0]["caught_by"])


def main():
    files = sorted(RESULTS.glob("*.json"))
    if not files:
        sys.exit(f"no results in {RESULTS}: run tools/judge.py first")
    drivers = sorted((driver_view(json.loads(f.read_text())) for f in files), key=lambda d: d["name"].lower())
    crash = json.loads(CRASH.read_text())["events"] if CRASH.exists() else []
    data = json.dumps(dict(drivers=drivers, findings=FINDINGS, crash=crash, bench=bench_view()), separators=(",", ":"))
    OUT.write_text(PAGE.replace("/*DATA*/null", data.replace("</", "<\\/")))
    print(f"wrote {OUT} ({len(drivers)} drivers, {OUT.stat().st_size // 1024} KiB)")


PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Ferry: Linux drivers on QNX, judged</title>
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Geist:wght@300..700&family=Geist+Mono:wght@400..600&display=swap" rel="stylesheet">
<style>
  /* Sherlog's console tokens (same author): one cool off-white, black type, one electric blue */
  :root {
    --bg: #f0f1fa; --sunk: #e4e6ef; --card: #ffffff; --line: #d9dbe7; --text: #000000; --muted: #5c5f6e;
    --ink: #1d1f28; --on-ink: #f0f1fa; --accent: #1a2ffb; --on-accent: #ffffff; --line-strong: #b3b6c6;
    --bad: #c8231a; --bad-soft: #ffe2df; --warn: #a86400; --warn-soft: #fff0d4; --ok: #0d7d48; --ok-soft: #dcf3e6;
    --signal: #ff4c41; --signal-wash: rgba(255, 76, 65, .1);
    --shadow: 0 6px 10px rgba(0, 0, 0, .04), 0 2px 4px rgba(0, 0, 0, .04);
    --radius-sm: 12px; --pill: 100px;
    --mono: "Geist Mono", ui-monospace, monospace; --sans: "Geist", ui-sans-serif, system-ui, sans-serif;
    --ease-quad: cubic-bezier(.25, .46, .45, .94); --ease-expo: cubic-bezier(.16, 1, .3, 1);
    color-scheme: light;
  }
  :root[data-theme="dark"] {
    --bg: #07080b; --sunk: #12141b; --card: #101219; --line: #22252f; --text: #f0f1fa; --muted: #9599a8;
    --ink: #f0f1fa; --on-ink: #07080b; --accent: #4b5dff; --line-strong: #3a3e4c;
    --bad: #ff5a4f; --bad-soft: #3a1513; --warn: #f2b14a; --warn-soft: #33260c; --ok: #b6f23a; --ok-soft: #1b2a0c;
    --signal: #ff5a4f; --signal-wash: rgba(255, 90, 79, .14); --shadow: none;
    color-scheme: dark;
  }
  * { box-sizing: border-box; }
  body { margin: 0; background: var(--bg); color: var(--text); font: 15px/1.5 var(--sans); -webkit-font-smoothing: antialiased; }
  button { font: inherit; color: inherit; cursor: pointer; }
  button:focus-visible { outline: 2px solid var(--accent); outline-offset: 2px; }
  .top { display: flex; align-items: stretch; border-bottom: 1px solid var(--line); min-height: 56px; }
  .brand { display: flex; align-items: center; gap: 10px; padding: 0 22px; border-right: 1px solid var(--line); font: 600 17px var(--mono); letter-spacing: .16em; }
  .brand i { width: 10px; height: 10px; border-radius: 3px; background: var(--accent); }
  .meta { flex: 1; min-width: 0; display: flex; flex-wrap: wrap; align-items: center; gap: 4px 24px; padding: 8px 22px; font: 13px/17px var(--mono); }
  .meta span { color: var(--muted); margin-right: 6px; }
  .views { display: flex; }
  .views button { position: relative; border: 0; border-left: 1px solid var(--line); background: none; padding: 0 20px; font: 500 12px var(--mono);
                  letter-spacing: .1em; text-transform: uppercase; color: var(--muted); transition: color .25s var(--ease-quad); }
  .views button:hover, .views button[aria-selected="true"] { color: var(--text); }
  .views button[aria-selected="true"]::after { content: ""; position: absolute; left: 0; right: 0; bottom: -1px; height: 2px; background: var(--text); }
  .theme { width: 56px; border: 0; border-left: 1px solid var(--line); background: none; font-size: 15px; }
  .theme:hover { background: var(--sunk); }
  .layout { display: grid; grid-template-columns: 360px minmax(0, 1fr) 340px; min-height: calc(100vh - 57px); }
  .col { min-width: 0; } .col + .col { border-left: 1px solid var(--line); }
  nav.col, aside.col { position: sticky; top: 0; align-self: start; max-height: 100vh; overflow-y: auto; }
  .pad { padding: 20px 22px; }
  .label { margin: 0 0 12px; font: 500 12px var(--sans); letter-spacing: .11em; text-transform: uppercase; color: var(--muted); }
  .filters { display: flex; gap: 6px; margin-bottom: 12px; flex-wrap: wrap; }
  .chip { border: 0; border-radius: var(--pill); padding: 4px 12px; background: var(--card); box-shadow: var(--shadow); font: 12px var(--mono); }
  .chip[aria-pressed="true"] { background: var(--ink); color: var(--on-ink); }
  .list { max-height: calc(100vh - 150px); overflow-y: auto; margin: 0 -22px; border-top: 1px solid var(--line); }
  .row { display: grid; grid-template-columns: minmax(0, 1fr) auto 38px; align-items: center; gap: 8px; width: 100%; border: 0; border-bottom: 1px solid var(--line);
         background: none; padding: 6px 22px; text-align: left; font: 13px var(--mono); transition: background-color .1s var(--ease-quad); }
  .row > span:first-child { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .row:hover:not([aria-pressed="true"]) { background: var(--sunk); }
  .row[aria-pressed="true"] { background: var(--ink); color: var(--on-ink); }
  .row small { text-align: right; font: 12px var(--mono); color: var(--muted); } .row[aria-pressed="true"] small { color: inherit; opacity: .75; }
  .strip { display: flex; height: 10px; border-radius: 2px; overflow: hidden; }
  .strip i { width: 3px; }
  .s-same { background: var(--line-strong); } .s-timing { background: var(--muted); } .s-undefined, .s-zero-length { background: var(--warn); } .s-differ { background: var(--bad); }
  .stats { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); border-bottom: 1px solid var(--line); }
  .stat { padding: 18px 22px; min-width: 0; } .stat + .stat { border-left: 1px solid var(--line); }
  .stat .label { margin: 0; }
  .big { margin: 8px 0 4px; font: 400 44px/1.05 var(--sans); letter-spacing: -.05em; font-variant-numeric: tabular-nums; white-space: nowrap; }
  .big .unit { margin-left: 6px; font-size: 18px; letter-spacing: 0; color: var(--muted); }
  .small { font: 13px var(--mono); color: var(--muted); }
  .explain { margin: 0; padding: 14px 22px; border-bottom: 1px solid var(--line); color: var(--muted); }
  .explain b { color: var(--text); font-weight: 500; }
  .head { display: flex; flex-wrap: wrap; align-items: baseline; gap: 6px 14px; }
  .head h2 { margin: 0; font: 500 24px var(--mono); letter-spacing: -.02em; }
  .badge { display: inline-flex; align-items: center; gap: 7px; margin: 0 18px 4px 0; font: 13px var(--mono); color: var(--muted); }
  .badge i { width: 9px; height: 9px; border-radius: 2px; } .badge b { color: var(--text); font-weight: 500; }
  .c-same { background: var(--ok-soft); color: var(--ok); } .c-timing { background: var(--sunk); color: var(--muted); }
  .c-undefined, .c-zero-length { background: var(--warn-soft); color: var(--warn); }
  .c-differ { background: var(--bad-soft); color: var(--bad); }
  .states { display: flex; flex-wrap: wrap; gap: 4px; margin: 14px 0 6px; }
  .st { width: 28px; height: 26px; border: 0; border-radius: 5px; font: 11px var(--mono); padding: 0; }
  .st.c-same { background: var(--card); color: var(--muted); }
  .st[aria-pressed="true"] { outline: 2px solid var(--accent); outline-offset: 1px; }
  .st[disabled] { opacity: .35; cursor: default; }
  table { width: 100%; border-collapse: collapse; font: 13px var(--mono); margin-top: 8px; table-layout: fixed; }
  th { text-align: left; color: var(--muted); font-weight: 400; border-bottom: 1px solid var(--line); padding: 5px 8px; }
  td { padding: 5px 8px; border-bottom: 1px solid var(--line); overflow-wrap: anywhere; vertical-align: top; }
  tr.diff td { background: var(--signal-wash); } tr.diff td:first-child { box-shadow: inset 2px 0 var(--signal); }
  td.none { color: var(--muted); }
  .section { margin: 22px 0 6px; font: 500 12px var(--sans); letter-spacing: .11em; text-transform: uppercase; color: var(--muted); }
  .bus { max-height: 420px; overflow-y: auto; }
  ul.log { list-style: none; margin: 0 -22px; padding: 0; border-top: 1px solid var(--line); }
  .log-item { padding: 14px 22px; border-bottom: 1px solid var(--line); animation: rise .35s var(--ease-expo); }
  .log-item .kind::before { content: ""; display: inline-block; width: 7px; height: 7px; margin-right: 8px; border-radius: 2px; background: var(--k); vertical-align: 1px; }
  .log-item.bug { --k: var(--bad); } .log-item.fixed { --k: var(--accent); } .log-item.qnx { --k: var(--warn); } .log-item.ferry { --k: var(--ink); }
  .up { display: inline-block; margin: 2px 0 4px; }
  .up.applied { color: var(--ok); } .up.applied::before { content: "\\2713\\00a0"; }
  .log-item b { display: block; font: 500 14px var(--sans); }
  .log-item p { margin: 4px 0; font-size: 14px; line-height: 1.45; color: var(--muted); }
  .link { border: 0; background: none; padding: 0; color: var(--accent); font: 13px var(--mono); text-decoration: none; }
  .link:hover { text-decoration: underline; }
  .kind { font: 600 10px var(--mono); letter-spacing: .1em; text-transform: uppercase; color: var(--muted); }
  @keyframes rise { from { opacity: 0; transform: translateY(6px); } }
  .tiles.four { grid-template-columns: repeat(2, minmax(0, 1fr)); }
  .tile .big small { font-size: 15px; color: var(--muted); }
  td.ok { color: var(--accent); } td.miss { color: var(--warn); }
  .tiles { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 1px; margin: 16px 0; background: var(--line); border: 1px solid var(--line); }
  .tile { background: var(--bg); padding: 14px 16px; min-width: 0; transition: background-color .25s var(--ease-quad); }
  .tile .label { margin: 0; }
  .tile .big { font-size: 34px; margin: 6px 0 2px; }
  .tile.gone { background: linear-gradient(var(--signal-wash), var(--signal-wash)), var(--bg); box-shadow: inset 0 0 0 1px var(--signal); }
  .tile.gone .big { color: var(--signal); }
  .act { position: relative; isolation: isolate; overflow: hidden; height: 44px; padding: 0 24px; border: 0; border-radius: var(--pill);
         background: var(--accent); color: var(--on-accent); font: 500 14px var(--sans); letter-spacing: .04em; text-transform: uppercase; transition: color .5s cubic-bezier(.35, 0, 0, 1); }
  .act::before { content: ""; position: absolute; inset: 0; z-index: -1; border-radius: inherit; background: var(--ink); transform: translateY(102%); transition: transform .5s cubic-bezier(.35, 0, 0, 1); }
  .act:hover::before { transform: none; } .act:hover { color: var(--on-ink); }
  .events { list-style: none; margin: 8px 0 0; padding: 0; display: grid; gap: 8px; }
  .events li { border-left: 2px solid var(--line); padding: 1px 0 1px 10px; font: 13px var(--mono); animation: rise .35s var(--ease-expo); }
  .events li.bug { border-color: var(--signal); } .events li.log { border-color: var(--warn); } .events li.slm { border-color: var(--accent); }
  @media (max-width: 1100px) { .top { flex-wrap: wrap; } .meta { flex: 1 1 60%; } .views { flex: 1 0 calc(100% - 56px); border-top: 1px solid var(--line); min-height: 44px; }
    .views button { flex: 1; padding: 0 8px; } .views button:first-child { border-left: 0; } .theme { border-top: 1px solid var(--line); }
    nav.col, aside.col { position: static; max-height: none; } .layout { grid-template-columns: 1fr; } .col + .col { border-left: 0; border-top: 1px solid var(--line); } .list { max-height: 320px; } }
  @media (max-width: 640px) { .stats, .tiles, .tiles.four { grid-template-columns: 1fr; } .stat + .stat { border-left: 0; border-top: 1px solid var(--line); } }
</style>
</head>
<body>
<header class="top">
  <div class="brand"><i></i>FERRY</div>
  <div class="meta" id="meta"></div>
  <div class="views" role="tablist" aria-label="Views" id="views"></div>
  <button class="theme" id="theme" aria-label="Switch theme">&#9680;</button>
</header>
<main class="layout">
  <nav class="col pad" aria-label="Drivers">
    <p class="label">Drivers</p>
    <div class="filters" id="filters"></div>
    <div class="list" id="list"></div>
  </nav>
  <section class="col" aria-live="polite">
    <div class="stats" id="stats"></div>
    <p class="explain">Each state is one random chip image. Linux runs the driver as a module, QNX runs the same
      source as its own process; the judge compares <b>every file</b> and <b>every byte on the I2C bus</b>.</p>
    <div class="pad" id="detail"></div>
  </section>
  <aside class="col pad" aria-label="Findings">
    <p class="label">Findings</p>
    <ul class="log" id="findings"></ul>
  </aside>
</main>
<script>
const DATA = /*DATA*/null;
const NAMES = { same: "identical", timing: "repeats only", undefined: "after UB, both caught", "zero-length": "zero-length writes", differ: "differ" };
const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
const cellOf = (v) => v == null ? '<td class="none">(absent)</td>' : `<td>${esc(v.replace(/\\\\n$/, ""))}</td>`;
let filter = "all", current = null, last = null, currentState = null;

const totals = { drivers: DATA.drivers.length, states: 0, same: 0, explained: 0, differ: 0 };
for (const d of DATA.drivers) {
  totals.states += d.states; totals.same += d.counts.same; totals.differ += d.counts.differ;
  totals.explained += d.counts.timing + d.counts.undefined + d.counts["zero-length"];
}
$("meta").innerHTML = `<div><span>drivers</span>Linux v6.8, unmodified</div><div><span>runs on</span>QNX 8.0, one process each</div>`
  + `<div><span>judged</span>${totals.drivers} drivers, ${totals.states} states</div>`;
$("stats").innerHTML = [
  ["Identical", (100 * totals.same / totals.states).toFixed(1), "%", `${totals.same} of ${totals.states} states`],
  ["Explained", totals.explained, "states", "repeats, UB both caught, zero-length"],
  ["Unexplained", totals.differ, "states", totals.differ ? "marked red" : "none"],
].map(([l, v, u, s]) => `<div class="stat"><p class="label">${l}</p><div class="big">${v}<span class="unit">${u}</span></div><div class="small">${s}</div></div>`).join("");

const noted = (d) => d.ub.length || d.findings.length || DATA.findings.some((f) => f.driver === d.name);
function drawFilters() {
  $("filters").innerHTML = [["all", "All"], ["notable", "Not identical"], ["bugs", "Findings"]]
    .map(([k, l]) => `<button class="chip" aria-pressed="${filter === k}" data-f="${k}">${l}</button>`).join("");
}
function drawList() {
  const keep = (d) => filter === "all" || (filter === "notable" && d.counts.same < d.states) || (filter === "bugs" && noted(d));
  $("list").innerHTML = DATA.drivers.filter(keep).map((d) =>
    `<button class="row" aria-pressed="${current === d}" data-d="${esc(d.name)}" title="${d.counts.same} of ${d.states} states identical"><span>${esc(d.name)}</span><span class="strip" aria-hidden="true">${d.classes.map((c) => `<i class="s-${c}"></i>`).join("")}</span><small>${d.counts.same}/${d.states}</small></button>`).join("");
}
function select(name, wanted) {
  current = last = DATA.drivers.find((d) => d.name === name);
  const pick = current.shown.find((s) => wanted && (s.cls === wanted || (wanted === "finding" && s.findings.length)))
    || current.shown.find((s) => s.cls !== "same") || current.shown[0];
  currentState = pick ? pick.state : null;
  drawList(); drawDetail();
}
function drawDetail() {
  const d = current;
  const badges = Object.entries(d.counts).filter(([, n]) => n).map(([c, n]) => `<span class="badge"><i class="s-${c}"></i><b>${n}</b> ${NAMES[c]}</span>`).join("");
  const shown = new Map(d.shown.map((s) => [s.state, s]));
  const chips = d.classes.map((c, i) => `<button class="st c-${c}" data-s="${i}" aria-pressed="${i === currentState}" ${shown.has(i) ? "" : "disabled"} title="state ${i}: ${NAMES[c]}">${i}</button>`).join("");
  const s = shown.get(currentState);
  let body = "";
  if (s) {
    const extra = [...s.ub.map((u) => u.includes(": Linux bug ") ? `Known Linux bug, out of UBSAN's sight: ${esc(u)}` : `UBSAN, both sides: ${esc(u)}`), ...s.findings.map(esc), s.note && esc(s.note)].filter(Boolean);
    body = `<div class="section">State ${s.state}: ${NAMES[s.cls]}</div>${extra.map((x) => `<div class="small">${x}</div>`).join("")}
      <table><colgroup><col style="width:34%"><col><col></colgroup><tr><th>file</th><th>Linux</th><th>QNX</th></tr>
      ${s.files.map(([l, a, b]) => `<tr class="${a === b ? "" : "diff"}"><td>${esc(l)}</td>${cellOf(a)}${cellOf(b)}</tr>`).join("")}</table>
      ${s.bus == null ? `<div class="section">I2C bus</div><div class="small">This state was judged before QNX's bus log was kept in full; rerun the judge to see it.</div>` : `<div class="section">I2C bus: ${s.bus.length} transactions</div>
      <div class="bus"><table><tr><th>Linux</th><th>QNX</th></tr>
      ${s.bus.map(([a, b]) => `<tr class="${a === b ? "" : "diff"}">${a == null ? '<td class="none">-</td>' : `<td>${esc(a)}</td>`}${b == null ? '<td class="none">-</td>' : `<td>${esc(b)}</td>`}</tr>`).join("")}</table></div>`}`;
  }
  $("detail").innerHTML = `<div class="head"><h2>${esc(d.name)}</h2><span class="small">${esc(d.file)}.c at ${d.addr}, ${esc(d.mode)} registers, bound in ${d.bound} of ${d.states} states</span></div>
    <div style="margin-top:10px">${badges}</div><div class="states">${chips}</div>
    <div class="small">${d.shown.length < d.states ? `Shown: every state that is not identical, then the first identical ones (${d.shown.length} of ${d.states}).` : ""}</div>${body}`;
}
$("findings").innerHTML = DATA.findings.map((f, k) => `<li class="log-item ${f.kind}"><span class="kind">${{ bug: "Linux bug, still upstream", fixed: "Linux v6.8 bug, fixed later", qnx: "QNX behaviour", ferry: "Ferry bug, found and fixed" }[f.kind]}</span>
  <b>${esc(f.title)}</b><p>${esc(f.text)}</p>${f.sent ? `<a class="link up${/applied/.test(f.status || "") ? " applied" : ""}" href="${esc(f.sent)}" target="_blank" rel="noopener">${esc(f.status || "fix sent upstream, 11 Dec 2026")}</a><br>` : ""}${DATA.drivers.some((d) => d.name === f.driver) ? `<button class="link" data-k="${k}">show ${esc(f.driver)}</button>` : ""}</li>`).join("");

document.addEventListener("click", (e) => {
  const t = e.target.closest("button"); if (!t) return;
  if (t.dataset.f) { filter = t.dataset.f; drawFilters(); drawList(); }
  else if (t.dataset.demo) { demo = true; bench = false; current = null; drawDemoPick(); drawList(); play(); }
  else if (t.dataset.bench) { bench = true; demo = false; clearTimeout(timer); current = null; drawDemoPick(); drawList(); drawBench(); }
  else if (t.dataset.play) play();
  else if (t.dataset.d) { demo = false; bench = false; clearTimeout(timer); drawDemoPick(); select(t.dataset.d); }
  else if (t.dataset.view) { demo = false; bench = false; clearTimeout(timer); drawDemoPick(); last ? select(last.name) : select(DATA.findings[0].driver, DATA.findings[0].cls); }
  else if (t.dataset.s) { currentState = +t.dataset.s; drawDetail(); }
  else if (t.dataset.k) { const f = DATA.findings[+t.dataset.k]; demo = false; bench = false; clearTimeout(timer); drawDemoPick();
    if (f.driver === "tsl2561" && DATA.crash.length) { demo = true; current = null; drawDemoPick(); drawList(); play(); } else select(f.driver, f.cls); }
});
let demo = false, timer = null;
const DEMO_TEXT = "Three drivers run as QNX SLM components, each in its own process and secpol type. One read of a file "
  + "that Linux v6.8's IIO core serves through a NULL callback kills tsl2561's process; SLM restarts it, the other two keep serving.";
let bench = false;
function drawDemoPick() {
  const tab = (on, attr, label) => `<button role="tab" aria-selected="${on}" ${attr}>${label}</button>`;
  $("views").innerHTML = tab(!bench && !demo, 'data-view="drivers"', "Drivers")
    + (DATA.bench ? tab(bench, 'data-bench="1"', "Can the judge be trusted?") : "")
    + (DATA.crash.length ? tab(demo, 'data-demo="1"', "Fault isolation") : "");
}
function drawBench() {
  const B = DATA.bench, s = B.self, a = B.absent, k = B.soak;
  const total = Object.values(s.counts).reduce((x, y) => x + y, 0);
  const real = B.mutants.filter((m) => m.id !== "control"), control = B.mutants.find((m) => m.id === "control");
  const caught = real.filter((m) => m.caught_by.length);
  const w = B.write, wtotal = Object.values(w.counts).reduce((x, y) => x + y, 0);
  // ak8975's one control difference is explained in EVIDENCE.md (its 50 ms autosuspend timer); any other is news
  const controlText = (by) => !by.length ? "no difference" : by.join() === "ak8975" ? "different only in one ak8975 state, where its 50 ms runtime-PM autosuspend fired between two reads (paced, Linux differs from itself the same way)" : `differences! ${esc(by.join(", "))}`;
  const explained = (c) => (c.same || 0) + (c.timing || 0) + (c.undefined || 0) + (c["zero-length"] || 0);
  const tile = (label, big, of, text) => `<div class="tile"><p class="label">${label}</p><div class="big">${big}<small> / ${of}</small></div><div class="small">${text}</div></div>`;
  const tiles = [
    s.drivers ? tile("Linux against Linux", s.counts.same || 0, total, `states Linux repeated exactly when run again; ${s.counts.timing || 0} differ in repeats only, ${total - (s.counts.same || 0) - (s.counts.timing || 0)} otherwise`) : "",
    w.drivers ? tile("Write-back", explained(w.counts), wtotal, `states the same or explained after ${w.writes} writes of what each writable file reads, and a second read of everything; ${w.drivers} drivers. ${w.counts.differ ? `${w.counts.differ} differ: ${esc(w.differ.join(", "))}, whose writes depend on when its cache runs out (paced, Linux differs from itself there too)` : "None differ."}`) : "",
    a.drivers ? tile("No chip on the bus", a.agree, a.drivers, `drivers the same on both sides with their chip missing; ${a.bound} bind anyway and serve errors, errno for errno`) : "",
    real.length ? tile("Bugs planted in the shim", caught.length, real.length, `caught by the judge${control ? `; the unchanged shim, run the same way: ${controlText(control.caught_by)}` : ""}`) : "",
    k ? tile("Soak", k.qnx.reads + k.qnx.restart_reads - Object.values(k.qnx.changed).reduce((x, y) => x + y, 0), k.qnx.reads + k.qnx.restart_reads,
      `reads on QNX that gave the first read's value (${k.drivers.length} drivers, ${k.readers} readers at once, ${k.restarts} restarts each). The rest: ${Object.keys(k.qnx.changed).map(esc).join(", ") || "none"}; on Linux the same files change: ${Object.keys(k.linux.changed).sort().join() === Object.keys(k.qnx.changed).sort().join() ? "yes" : "no"}. ${k.qnx.died.length} processes died.`) : "",
    B.reach ? tile("Builds against the shim", B.reach.links, Object.values(B.reach).reduce((x, y) => x + y, 0),
      `single-file I2C drivers in Linux v6.8's IIO and hwmon that compile and link unchanged (tools/reach.py); building is not working, the judge shows that`) : "",
  ].join("");
  const sn = B.sensors, pre = (t) => `<pre style="margin:0;padding:12px;background:var(--card);box-shadow:var(--shadow);border-radius:var(--radius-sm);overflow:auto;font:12px var(--mono)">${esc(t)}</pre>`;
  const app = sn ? `<div class="section">One application, both systems</div><p class="explain" style="padding:0 0 12px;border:0">tools/ferry-sensors.c, built once for Linux and once for QNX, reading ${esc(sn.drivers.join(", "))} on one bus with the same chip state${sn.types ? ", on QNX each driver in its own restricted secpol type" + (sn.refused && sn.refused.length ? ` (${sn.refused.length} refusals)` : ", nothing refused") : ""}: <b>${sn.same ? "the same printout, character for character" : "the printouts differ"}</b>.</p>
    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px"><div><p class="label">Linux</p>${pre(sn.linux)}</div><div><p class="label">QNX 8.0</p>${pre(sn.qnx)}</div></div>` : "";
  const dk = B.ddk, worst = (k) => Math.max(...dk.readings.map((r) => r[k]));
  const bus = dk ? `<div class="section">Another bus, the same driver</div><p class="explain" style="padding:0 0 12px;border:0">Linux's bmp280 (three files, unchanged) on target/i2c-sim.c, a second I2C DDK bus driver we wrote on 9 Dec 2026 for Parole, our earlier prototype, whose chip computes its registers from a physical truth. Every reading within <b>${(worst("pressure_err") * 100).toFixed(2)} Pa and ${worst("temp_err").toFixed(3)} C</b> of the truth read just before or after it; ${dk.bus_reads} reads and ${dk.bus_writes} writes through i2c-sim.</p>
    ${pre(dk.readings.map((r) => `bmp280 ${r.temp_c.toFixed(3).padStart(7)} C ${r.pressure_hpa.toFixed(3).padStart(9)} hPa   truth ${r.truth[0][0].toFixed(2).padStart(6)} C ${r.truth[0][1].toFixed(2).padStart(8)} hPa`).join("\\n"))}` : "";
  const pr = B.prio, n = (k) => (pr.cases[k] || 0);
  const prio = pr ? `<div class="section">Priorities, kept through the driver</div><p class="explain" style="padding:0 0 12px;border:0">A sysfs read is a QNX message to the driver's process, and QNX runs the driver at its reader's priority, raised to that of a higher-priority reader waiting. ${esc(pr.driver)} (a read sleeps ~120 ms in the driver), readers at priority 50, 5 and both; pidin at 60 records priorities only, nothing is timed. ${pr.ok ? "<b>No sample showed the driver at any other priority.</b>" : "<b>Some samples did not match: see results/prio-demo.json.</b>"}</p>
    ${pre([`idle                 driver at its own priority, ${pr.own}`,
           `reader at 50         ${n("50/served")} samples: driver at 50`,
           `reader at 5          ${n("5/served")} samples: driver at 5`,
           `readers at 5 and 50  ${n("5 50/served")} samples: driver at the priority of the reader it serves`,
           `                     ${n("5 50/boosted")} samples: driver at 50 serving the 5, while the 50 waits`].join("\\n"))}` : "";
  const sp = B.secpol;
  const secpol = sp ? `<div class="section">secpol, enforced</div><p class="explain" style="padding:0 0 12px;border:0">Each driver's secpol type may attach only its own sysfs paths. With the types restricted, QNX refuses a driver started in another driver's type; as root, unrestricted, the same program binds. <b>${sp.ok ? "Every case as the policy says." : "Not as the policy says."}</b>${B.own_type ? ` Every judged driver has its own type, restricted: ${B.own_type.drivers} drivers, each started in its own type and judged again against Linux (${Object.values(B.own_type.counts).reduce((a, b) => a + b, 0)} states with the write-back pass), ${B.own_type.differ.length ? "<b>differ: " + esc(B.own_type.differ.join(", ")) + "</b>" : "the same or explained as in the judge's run"}.` : ""}</p>
    ${pre(sp.cases.map((c) => `${c.case.padEnd(32)} probe ${(c.probe || "?").padEnd(6)}  ${c.probe === "bound" ? "read " + (c.read || "") : (c.err || "")}`).join("\\n"))}` : "";
  const ku = B.kunit ? `<div class="section">Linux's own unit tests</div><p class="explain" style="padding:0 0 12px;border:0">Tests from Linux ${esc(B.kunit.linux)} for code the shim carries, unmodified, each built against the shim into one program and run on QNX. <b>${B.kunit.tests.filter((t) => Object.values(t.cases).every(Boolean)).length} of ${B.kunit.tests.length} pass.</b> The IIO one caught a Ferry bug the judge had not (Findings). Against the planted bugs they catch ${esc(Object.entries(B.kunit.mutants).filter(([, m]) => m.caught).map(([id]) => id).join(", "))}.</p>
    ${pre(B.kunit.tests.map((t) => `${t.exe.padEnd(30)} ${Object.values(t.cases).filter(Boolean).length}/${Object.keys(t.cases).length}  ${t.source}`).join("\\n"))}` : "";
  const mt = B.modtests, sum = (k) => mt.cases.reduce((x, c) => x + c[k], 0);
  const maint = mt ? `<div class="section">The hwmon maintainer's tests</div><p class="explain" style="padding:0 0 12px;border:0">Guenter Roeck's module-tests (github.com/groeck/module-tests), read as data by tools/modtests.py: each script's registers in Ferry's i2c-stub-like chip, its driver bound on Linux and on QNX, its checks applied to both. <b>${mt.cases.filter((c) => c.cls === "same" || c.explained).length} of ${mt.cases.length} chips: QNX serves Linux's files; of ${sum("checked")} checks, Linux v6.8 passes ${sum("linux")} and QNX ${sum("qnx")}.</b> Why the others fail, on both sides: ${mt.reasons.map(([r, n]) => `${n} ${esc(r)}`).join("; ")}.</p>
    ${pre(mt.cases.map((c) => `${(c.script + " " + c.chip).padEnd(26)} ${(c.cls === "same" ? "same files" : c.explained ? "same but a known Linux bug" : c.cls).padEnd(28)} checks: linux ${String(c.linux).padStart(3)}/${c.checked}  qnx ${String(c.qnx).padStart(3)}/${c.checked}`).join("\\n"))}` : "";
  const rows = real.map((m) => `<tr><td>${esc(m.id)}</td><td>${esc(m.what)}</td>${m.caught_by.length
    ? `<td class="ok">caught by ${esc(m.caught_by.join(", "))}<br><span class="small">${esc(m.first[0] + ": " + m.first[1].diffs[0].slice(0, 140))}</span></td>`
    : `<td class="miss">not caught by ${esc(m.drivers.join(", "))}</td>`}</tr>`).join("");
  $("detail").innerHTML = `<div class="head"><h2>can the judge be trusted?</h2><span class="small">tools/bench.py; correctness only, nothing is timed</span></div>
    <p class="explain" style="padding:12px 0;border:0">Checks on the judge itself: does Linux agree with itself, do the drivers' store() paths agree too, do they fail the same way when their chip is missing, does the judge catch bugs planted in Ferry's shim, and do drivers keep their answers under parallel readers and restarts.</p>
    <div class="tiles four">${tiles}</div>
    ${app}
    ${bus}
    ${prio}
    ${secpol}
    ${maint}
    ${ku}
    ${rows ? `<div class="section">Planted bugs, one at a time</div><table><colgroup><col style="width:24%"><col style="width:36%"><col></colgroup><tr><th>bug</th><th>what it breaks</th><th>verdict</th></tr>${rows}</table>` : ""}`;
}
function drawDemo() {
  $("detail").innerHTML = `<div class="head"><h2>fault isolation</h2><span class="small">recorded on QNX 8.0 by tools/crash_demo.py</span></div>
    <p class="explain" style="padding:12px 0;border:0">${DEMO_TEXT}</p>
    <button class="act" data-play="1">Replay</button>
    <div class="tiles">${["si7020", "tmp102", "tsl2561"].map((d) => `<div class="tile" id="t-${d}"><p class="label">${d}</p><div class="big">-</div><div class="small" id="s-${d}">waiting</div></div>`).join("")}</div>
    <div class="section">What SLM saw</div><ul class="events" id="events"></ul>`;
}
function play() {
  clearTimeout(timer); drawDemo();
  const evs = DATA.crash; let i = 0;
  const step = () => {
    while (i < evs.length) {
      const ev = evs[i++];
      if (ev.kind === "frame") {
        for (const d of ["si7020", "tmp102", "tsl2561"]) {
          const t = $("t-" + d); if (!t) return;
          t.classList.toggle("gone", ev[d] == null);
          t.querySelector(".big").textContent = ev[d] ?? "gone";
          $("s-" + d).textContent = ev[d] == null ? "no answer: process gone" : `frame ${ev.k}`;
        }
        timer = setTimeout(step, 1000);     // the demo's own pace: one frame a second
        return;
      }
      if (ev.kind === "slm" && ev.text.includes("restarted") && $("s-" + ev.driver)) {
        $("s-" + ev.driver).textContent = "restarted by SLM";
        $("t-" + ev.driver).classList.add("gone");
        timer = setTimeout(() => { $("t-" + ev.driver)?.classList.remove("gone"); step(); }, 1200);
        list_add(ev);
        return;
      }
      list_add(ev);
    }
  };
  function list_add(ev) {
      const list = $("events"); if (!list) return;
      list.insertAdjacentHTML("beforeend", `<li class="${ev.kind}">${esc({ slm: "slm: ", log: "slm log: ", bug: "trigger: ", note: "" }[ev.kind] + ev.text)}</li>`);
  }
  step();
}
$("theme").onclick = () => { const r = document.documentElement; r.dataset.theme = r.dataset.theme === "dark" ? "" : "dark"; };
drawFilters(); drawDemoPick();
// report.html#bench and #demo open those pages, so the README can link straight to them
const deep = { "#bench": "[data-bench]", "#demo": "[data-demo]" }[location.hash];
if (deep && document.querySelector(deep)) document.querySelector(deep).click();
else select(DATA.findings[0].driver, DATA.findings[0].cls);
</script>
</body>
</html>
"""

if __name__ == "__main__":
    main()
