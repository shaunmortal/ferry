#!/usr/bin/env python3
"""Checks for the judge's classes, the benchmark's verdicts and the report's rebuilt QNX side:
python3 ferry/tools/test_judge.py"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bench import verdict  # noqa: E402
from kunit import ktap, selftest  # noqa: E402
from judge import DRIVERS, collapse, compare, linux_bug, san_sites, ub_both  # noqa: E402
from report import qnx_side  # noqa: E402

DRV = dict(file="tmp006")
POLL = ["w 40 02", "r 40 00 80"]          # a status poll: pointer write, then the read


def side(files, log, san=()):
    return (dict(files), list(log), list(san))


def test_collapse_drops_repeats_but_keeps_writes():
    assert collapse(POLL * 3 + ["w 40 01 05"]) == ["w 40 02 | r 40 00 80", "w 40 01 05"]
    writes = ["w 40 01 05", "w 40 03 00", "w 40 01 05"]          # a write repeated, not in a row
    assert collapse(writes) == writes
    assert collapse(["w 40 01 05", "w 40 01 05"]) == ["w 40 01 05"]


def test_compare_classes():
    f = {"iio/in_temp_raw": "42"}
    assert compare(side(f, POLL), side(f, POLL)) == ([], "same")
    assert compare(side(f, POLL * 3), side(f, POLL))[1] == "timing"
    assert compare(side(f, POLL), side(f, POLL + ["w 40 01 05"]))[1] == "differ"
    assert compare(side(f, POLL), side({"iio/in_temp_raw": "43"}, POLL))[1] == "differ"
    assert compare(side(f, POLL * 2), side({"iio/in_temp_raw": "43"}, POLL))[1] == "differ"
    assert compare(side(f, ["w 40"] + POLL), side(f, POLL))[1] == "zero-length"
    assert compare(side(f, POLL), side(f, ["w 40"] + POLL))[1] == "differ"     # QNX sending one is not that


def test_verdict_undefined_needs_both_sides_and_the_drivers_own_code():
    site = "UBSAN: array-index-out-of-bounds in tmp006.c:114:13"
    qsan = ["tmp006.c:114:13: runtime error: index 7 out of bounds for type 'int [5][2]'"]
    a, b = side({"x": "1"}, POLL), side({"x": "2"}, POLL, qsan)
    from judge import san_sites
    lsan = set(san_sites([site]))
    assert lsan and set(san_sites(qsan)) == lsan, (san_sites([site]), san_sites(qsan))
    assert verdict(DRV, a, b, lsan)[0] == "undefined"
    assert verdict(DRV, a, b, set())[0] == "differ"
    assert verdict(DRV, a, None, lsan)[0] == "incomplete"


def test_report_rebuilds_qnx_side_from_diff_lines():
    r = dict(same=False, linux={"a": "1\\n", "b": "2"}, linux_bus=["w 40 01"],
             diffs=["a: linux '1\\\\n' qnx '7\\\\n'", "b: linux '2' qnx '(absent)'",
                    "bus: linux ['w 40 01'] qnx ['w 40 02']"])
    files, bus = qnx_side(r)
    assert files == {"a": "7\\n", "b": None} and bus == ["w 40 02"], (files, bus)
    r = dict(same=False, linux={"a": "1"}, linux_bus=["w 40 01"] * 2,
             diffs=["bus: the same but for repeats: linux 2 messages, qnx 1"])
    assert qnx_side(r) == ({"a": "1"}, None)



def test_linux_bug_explains_only_its_own_files_and_never_the_bus():
    lm87 = DRIVERS["lm87"]
    assert linux_bug(lm87, ["hwmon/vrm: linux '255' qnx '0'"])
    assert not linux_bug(lm87, ["hwmon/vrm: linux '255' qnx '0'", "bus: linux [] qnx []"])
    assert not linux_bug(lm87, ["hwmon/in0_input: linux '1' qnx '2'"])
    assert not linux_bug(DRIVERS["tmp102"], ["hwmon/vrm: linux '255' qnx '0'"])
    # the write-back pass reads each file again after writing it, as after/<file>
    assert linux_bug(lm87, ["after/hwmon/vrm: linux '255' qnx '0'", "hwmon/vrm: linux '255' qnx '0'"])
    assert not linux_bug(lm87, ["after/hwmon/in0_input: linux '1' qnx '2'"])


def test_ub_both_counts_a_split_drivers_core_as_its_own_code():
    lsan = set(san_sites(["UBSAN: array-index-out-of-bounds in /b/adxl313_core.c:291:27"]))
    qnx = ["../x/adxl313_core.c:291:27: runtime error: index -3 out of bounds for type 'int [10][2]'"]
    assert ub_both(DRIVERS["adxl313"], lsan, qnx)
    assert not ub_both(DRIVERS["tmp102"], lsan, qnx)


def test_ktap_reads_each_case_and_its_failure_lines():
    out = ("    # Subtest: iio-format\n    1..2\n    ok 1 a_case\n"
           "    # x.c:171: Expected (buf) == (\"1\"), but \"2\" != \"1\"\n    not ok 2 b_case\n")
    assert ktap(out) == ({"a_case": True, "b_case": False}, ['x.c:171: Expected (buf) == ("1"), but "2" != "1"'])
    assert selftest("t", "exit=0\n") == ({"t": True}, [])
    assert selftest("t", "str '0\\n', base 10, expected 0/0, got -22\nexit=0\n")[0] == {"t": False}


if __name__ == "__main__":
    tests = [(k, v) for k, v in globals().items() if k.startswith("test_")]
    for name, t in tests:
        t()
        print(f"ok  {name}")
    print(f"{len(tests)} checks passed")
