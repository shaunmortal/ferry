#!/usr/bin/env python3
"""Linux's own unit test for the IIO core's value formatting, drivers/iio/test/iio-test-format.c
of v6.8, unmodified, run on QNX against Ferry's shim (shim/include/kunit/test.h gives it a main
that prints KTAP). Its expected strings are the ones the IIO core prints on Linux.

  python3 ferry/tools/kunit.py              the test against the shim installed in /tmp/ferry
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

EXE = "ferry-kunit-iio-test-format"
SOURCE = "Linux v6.8 drivers/iio/test/iio-test-format.c (KUnit, Lars-Peter Clausen), unmodified"
OUT = REPO / "results" / "kunit.json"


def ktap(out):
    """{case: passed} and the failure lines of one suite's KTAP"""
    cases = {m.group(2): not m.group(1) for m in re.finditer(r"^    (not )?ok \d+ (\S+)$", out, re.M)}
    fails = [line.strip()[2:] for line in out.splitlines() if line.startswith("    # ") and ".c:" in line]
    return cases, fails


def run_test(where):
    out = run(QNX, f"cd {where} && LD_LIBRARY_PATH={QNX_DIR} ./{EXE}; echo exit=$?\n")
    cases, fails = ktap(out)
    if not cases or "exit=" not in out:
        raise SystemExit(f"{EXE} printed no KTAP:\n{out[-2000:]}")
    return cases, fails


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mutants", action="store_true", help="also run it against each planted bug")
    args = ap.parse_args()
    cases, fails = run_test(QNX_DIR)
    print(f"{sum(cases.values())} of {len(cases)} cases pass on QNX" + "".join(f"\n  {f}" for f in fails))
    saved = json.loads(OUT.read_text()) if OUT.exists() else {}
    res = dict(suite="iio-format", source=SOURCE, cases=cases, failures=fails, mutants=saved.get("mutants", {}))
    if args.mutants:
        res["mutants"] = {}
        for m in (m for m in MUTANTS if m["file"]):
            build(m, [], extra=[EXE])
            mc, _ = run_test(MUTANT_DIR)
            failed = sorted(c for c, ok in mc.items() if not ok)
            res["mutants"][m["id"]] = dict(what=m["what"], caught=bool(failed), failed=failed)
            print(f"  {m['id']:30} {'caught by ' + ', '.join(failed) if failed else 'not caught'}")
    OUT.write_text(json.dumps(res, indent=1) + "\n")
    return 0 if all(cases.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
