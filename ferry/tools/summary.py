#!/usr/bin/env python3
"""summary: the judge's results (results/judge/*.json) as one markdown table, one row a driver.

    tools/summary.py            print the table
    tools/summary.py DIR        the same for other judge results (results/judge-write)
"""
import json
import sys
from pathlib import Path

RESULTS = Path(__file__).resolve().parents[2] / "results" / "judge"
CLASSES = ("same", "timing", "undefined", "zero_length")


def row(j):
    n = j["states"]
    counts = {k: j.get(k, 0) for k in CLASSES}
    counts["differ"] = n - sum(counts.values())
    bound = sum(r.get("probe") == "bound\\n" for r in j["results"])
    notes = sorted({u for r in j["results"] for u in r.get("ub", [])})
    notes += sorted({f.split(":")[0] + ": value returned as an error" for r in j["results"] for f in r.get("findings", [])})
    return n, bound, counts, notes


def main():
    where = Path(sys.argv[1]) if len(sys.argv) > 1 else RESULTS
    files = sorted(where.glob("*.json"))
    if not files:
        sys.exit(f"no results in {where}: run tools/judge.py first")
    print("| driver | states | bound | identical | repeats only | after UB both caught | zero-length writes | differ | notes |")
    print("|---|---|---|---|---|---|---|---|---|")
    total = dict.fromkeys(CLASSES + ("differ",), 0)
    states = 0
    for f in files:
        j = json.loads(f.read_text())
        n, bound, c, notes = row(j)
        states += n
        for k in total:
            total[k] += c[k]
        print(f"| {j['driver']} | {n} | {bound} | {c['same']} | {c['timing']} | {c['undefined']} | {c['zero_length']} "
              f"| {c['differ']} | {'; '.join(notes)} |")
    print(f"| **{len(files)} drivers** | {states} | | {total['same']} | {total['timing']} | {total['undefined']} "
          f"| {total['zero_length']} | {total['differ']} | |")


if __name__ == "__main__":
    main()
