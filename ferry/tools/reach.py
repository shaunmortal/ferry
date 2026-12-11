#!/usr/bin/env python3
"""How far does the shim reach? Every single-source I2C driver module in Linux v6.8's drivers/iio and
drivers/hwmon, compiled and linked against the shim unmodified. Compiling and linking is not working:
only the judge (tools/judge.py) shows that. This counts what the shim already covers, and what is missing.

    git clone --depth 1 --branch v6.8 --filter=blob:none --sparse https://github.com/torvalds/linux.git \\
        ferry/reach/linux-v6.8 && git -C ferry/reach/linux-v6.8 sparse-checkout set drivers/iio drivers/hwmon
    python3 ferry/tools/reach.py            # list, build in qnx-build, write results/ferry-reach.json
    python3 ferry/tools/reach.py --no-build # only read the last build
"""
import collections
import json
import re
import subprocess
import sys
from pathlib import Path

FERRY = Path(__file__).resolve().parent.parent
REPO = FERRY.parent
LINUX = FERRY / "reach" / "linux-v6.8"
BUILD = FERRY / "reach" / "build"
LIST = FERRY / "reach" / "drivers.txt"
OUT = REPO / "results" / "ferry-reach.json"
sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import DRIVERS  # noqa: E402
JUDGED = {d["file"] for d in DRIVERS.values()}   # the drivers tools/judge.py compares, by source file

MODULE = re.compile(r"^obj-[^\s+:=]*\s*[+:]?=\s*(.*)$")
COMPOSITE = re.compile(r"^([\w-]+)-(?:objs|y|\$\([^)]*\))\s*[+:]?=")


def makefile_lines(path):
    """Kbuild lines with their continuations joined."""
    return re.sub(r"\\\n", " ", path.read_text(errors="replace")).splitlines()


def single_source_modules():
    """(name, source) for each module built from one .c file of the same name."""
    found = []
    for mk in sorted(LINUX.glob("drivers/*/**/Makefile")) + sorted(LINUX.glob("drivers/*/Makefile")):
        lines = makefile_lines(mk)
        composite = {m.group(1) for m in map(COMPOSITE.match, lines) if m}
        for m in filter(None, map(MODULE.match, lines)):
            for obj in m.group(1).split():
                name = obj[:-2] if obj.endswith(".o") else None
                src = mk.parent / f"{name}.c" if name else None
                if name and name not in composite and src.exists():
                    found.append((name, src))
    return sorted(set(found))


def is_i2c(src):
    return "struct i2c_driver" in src.read_text(errors="replace")


def first_error(text):
    """The first thing that stopped the compiler, named so that drivers can be grouped by it."""
    for line in text.splitlines():
        if m := re.search(r"fatal error: (\S+): No such file", line):
            return f"header {m.group(1)}"
        if m := re.search(r"implicit declaration of function '(\w+)'", line):
            return f"function {m.group(1)}"
        if m := re.search(r"error: (.*)", line):
            return re.sub(r"'[^']*'", "'…'", m.group(1))[:80]
    return "unknown"


def undefined(text):
    return sorted(set(re.findall(r"undefined reference to [`'](\w+)'", text)))


def verdict(name):
    if (BUILD / f"ferry-{name}").exists():
        return dict(result="links")
    lerr = BUILD / f"{name}.lerr"
    if (BUILD / f"{name}.o").exists() and lerr.exists():
        return dict(result="link fails", missing=undefined(lerr.read_text(errors="replace")))
    err = BUILD / f"{name}.err"
    return dict(result="compile fails", missing=[first_error(err.read_text(errors="replace") if err.exists() else "")])


def main():
    if not LINUX.exists():
        sys.exit(__doc__)
    drivers = [(n, s) for n, s in single_source_modules() if is_i2c(s)]
    if "--no-build" not in sys.argv:
        LIST.write_text("".join(f"{n} {s.relative_to(REPO)}\n" for n, s in drivers))
        subprocess.run(["env/run.sh", "ferry/tools/reach.sh", str(LIST.relative_to(REPO))], cwd=REPO, check=True)
    rows = [dict(driver=n, source=str(s.relative_to(LINUX)), judged=n in JUDGED, **verdict(n)) for n, s in drivers]
    counts = collections.Counter(r["result"] for r in rows)
    blockers = collections.Counter(x for r in rows if r["result"] != "links" for x in r["missing"])
    OUT.write_text(json.dumps(dict(linux="v6.8 (e8f897f4afef)", drivers=rows, counts=counts,
                                   blockers=blockers.most_common()), indent=1))
    print(f"{len(rows)} single-source I2C driver modules in drivers/iio and drivers/hwmon")
    for k, v in counts.most_common():
        print(f"  {k}: {v} (judged: {sum(r['judged'] for r in rows if r['result'] == k)})")
    print("most common blockers:")
    for x, n in blockers.most_common(15):
        print(f"  {n:3} {x}")


if __name__ == "__main__":
    main()
