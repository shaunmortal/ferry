#!/usr/bin/env python3
"""Linux's own unit tests for code the shim carries, unmodified, run on QNX against Ferry's shim:
v6.8's KUnit tests for the IIO core's value formatting and for GENMASK (shim/include/kunit/test.h
gives each a main that prints KTAP), and its lib self-test for kstrto*, which reports a failure
with WARN (FERRY_SELFTEST makes its module_init the program). Their expected values are Linux's.

  python3 ferry/tools/kunit.py              the tests against the shim installed in /tmp/ferry
  python3 ferry/tools/kunit.py --mutants    and against each planted bug of tools/bench.py

Results in results/kunit.json."""
import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import MUTANT_DIR, MUTANTS, QNX, build  # noqa: E402
from judge import QNX_DIR, REPO, run  # noqa: E402

TESTS = [
    dict(exe="ferry-kunit-iio-test-format", kind="kunit",
         source="drivers/iio/test/iio-test-format.c (KUnit): the IIO core's value formatting"),
    dict(exe="ferry-kunit-test_bits", kind="kunit", source="lib/test_bits.c (KUnit): GENMASK and GENMASK_ULL"),
    dict(exe="ferry-selftest-test-kstrtox", kind="selftest",
         source="lib/test-kstrtox.c (self-test module): kstrto* on 477 strings, a WARN for each wrong answer"),
]
OUT = REPO / "results" / "kunit.json"


def ktap(out):
    """{case: passed} and the failure lines of one suite's KTAP"""
    cases = {m.group(2): not m.group(1) for m in re.finditer(r"^    (not )?ok \d+ (\S+)$", out, re.M)}
    fails = [line.strip()[2:] for line in out.splitlines() if line.startswith("    # ") and ".c:" in line]
    return cases, fails


def selftest(name, out):
    """a lib self-test passes, as in dmesg, when it prints nothing; each line it prints is a WARN"""
    fails = [line for line in out.splitlines() if line.strip() and not line.startswith("exit=")]
    return {name: not fails}, fails


def run_test(t, where):
    out = run(QNX, f"cd {where} && LD_LIBRARY_PATH={QNX_DIR} ./{t['exe']} 2>&1; echo exit=$?\n")
    if "exit=" not in out:
        raise SystemExit(f"{t['exe']} did not run:\n{out[-2000:]}")
    cases, fails = ktap(out) if t["kind"] == "kunit" else selftest(t["exe"].split("-", 2)[2], out)
    if not cases:
        raise SystemExit(f"{t['exe']} printed no KTAP:\n{out[-2000:]}")
    return cases, fails


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mutants", action="store_true", help="also run them against each planted bug")
    args = ap.parse_args()
    tests = []
    for t in TESTS:
        cases, fails = run_test(t, QNX_DIR)
        tests.append(dict(exe=t["exe"], source=t["source"], cases=cases, failures=fails))
        print(f"{t['exe']}: {sum(cases.values())} of {len(cases)} pass" + "".join(f"\n  {f}" for f in fails[:10]))
    saved = json.loads(OUT.read_text()) if OUT.exists() else {}
    res = dict(linux="v6.8", tests=tests, mutants=saved.get("mutants", {}))
    if args.mutants:
        res["mutants"] = {}
        for m in (m for m in MUTANTS if m["file"]):
            build(m, [], extra=[t["exe"] for t in TESTS])
            failed = sorted(f"{t['exe']}: {c}" for t in TESTS for c, ok in run_test(t, MUTANT_DIR)[0].items() if not ok)
            res["mutants"][m["id"]] = dict(what=m["what"], caught=bool(failed), failed=failed)
            print(f"  {m['id']:30} {'caught by ' + '; '.join(failed) if failed else 'not caught'}")
    OUT.write_text(json.dumps(res, indent=1) + "\n")
    return 0 if all(all(t["cases"].values()) for t in tests) else 1


if __name__ == "__main__":
    sys.exit(main())
