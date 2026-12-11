#!/usr/bin/env python3
"""The hwmon maintainer's own tests, on QNX. Guenter Roeck's module-tests (third_party/module-tests,
GPL-2.0) test each hwmon driver against i2c-stub: a script loads a chip's registers, binds the driver
and checks every sysfs file against the value it expects. This
reads those scripts as data (it never runs them), loads the same registers into Ferry's chip on
Linux and on QNX, and checks both: QNX against Linux, as the judge does, and each side against the
values the script expects. Saved to results/module-tests.json.

    python3 ferry/tools/modtests.py [--list] [script ...]
"""
import argparse
import json
import re
import shlex
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from judge import (DRIVERS, LINUX_BUILD, REPO, compare, linux_bug, linux_script, parse, qnx_script,  # noqa: E402
                   run, to_qnx, write_states)

MT = REPO / "ferry/third_party/module-tests"
LINUX_DRIVERS = REPO / "ferry/third_party/linux/drivers"
OUT = REPO / "results/module-tests.json"
STATES = LINUX_BUILD / "module-tests"
SOURCE = "github.com/groeck/module-tests 903f6450 (third_party/module-tests/UPSTREAM)"
KNOWN = {"device", "driver", "hwmon", "modalias", "power", "subsystem", "uevent"}   # common.sh dotest()
NUM = r"(?:0x[0-9a-fA-F]+|[0-9]+)"


def num(tok, hexdefault=False):
    """a register or value token as i2cset reads it (0x.. hex, else decimal), or None"""
    tok = tok.strip("'\"")
    if re.fullmatch(r"0x[0-9a-fA-F]+", tok):
        return int(tok, 16)
    if re.fullmatch(r"[0-9a-fA-F]+", tok) and hexdefault:
        return int(tok, 16)
    return int(tok) if tok.isdigit() else None


def strip_comments(text):
    """without comments, and with continued lines (a trailing backslash) joined"""
    text = re.sub(r"\\\n", " ", text)
    return "\n".join(re.sub(r"(^|\s)#(?![{#]).*", "", line) for line in text.splitlines())


def arrays(text):
    """{name: [token]} for every `name=( ... )` in text, in order (later ones win)"""
    return {m.group(1): shlex.split(m.group(2)) for m in re.finditer(r"\b(\w+)=\(([^)]*)\)", text, re.S)}


def functions(text):
    """{name: body} for `name() { ... }` at the start of a line"""
    out = {}
    for m in re.finditer(r"^(\w+)\s*\(\)\s*\n?\{\n(.*?)\n\}", text, re.M | re.S):
        out[m.group(1)] = m.group(2)
    return out


EVENT = re.compile(
    r"(?P<arr>\b(?P<an>\w+)=\((?P<av>[^)]*)\))"
    r"|(?P<scalar>^\s*(?:local\s+)?(?P<sn>\w+)=(?P<sv>[^\s(][^\s;]*)\s*$)"
    r"|(?P<loop>i2cset[^\n]*\$\{(?P<ln>\w+)\[\$\w+\]\}\s+(?P<lsz>[bw]))"
    r"|(?P<ident>i2cset[^\n]*\s\$(?P<iv>\w+)\s+\$(?P=iv)\s+(?P<idsz>[bw]))"
    r"|(?P<install>install_regs\s+\S+\s+\S+\s+(?P<iarr>\w+)\[@\](?:\s+(?P<isz>[bw]))?)"
    r"|(?P<helper>^\s*(?P<hf>\w+)\s+(?P<harr>\w+)\[@\]\s*$)"
    r"|(?P<set>i2cset\s+(?:-\w\s+)*\S+\s+\S+\s+(?P<reg>" + NUM + r")\s+(?P<val>" + NUM + r")\s*(?P<ssz>[bw])?\s*$)"
    r"|(?P<newdev>echo\s+(?P<nc>[\w$.{}-]+)\s+(?P<na>[\w$.{}]+)\s*>\s*\S*new_device)"
    r"|(?P<inst>do_instantiate\s+(?P<dc>[\w$.{}-]+)\s+(?P<da>[\w$.{}]+))"
    r"|(?P<stub>(?:load_i2c_stub|modprobe\s+i2c-stub)(?P<sa>[^\n]*))"
    r"|(?P<remove>\bdo_remove\s|delete_device\b)"
    r"|(?P<dotest>\bdotest\s+(?P<dopts>(?:-[pq]\s+)*)(?P<dattrs>\w+)\[@\]\s+(?P<dvals>\w+)\[@\])"
    r"|(?P<call>^\s*runtest\s+(?P<cargs>[^\n]*)$)", re.M)


def subst(tok, env):
    """expand $x and ${x} from env (scalars only); None when something is left unexpanded"""
    out = re.sub(r"\$\{(\w+)\}|\$(\w+)", lambda m: str(env.get(m.group(1) or m.group(2), "\0")), tok)
    return None if "\0" in out or "$" in out else out


def poke(env, reg, val, size):
    """i2cset on the chip env holds: a byte write sets a word's low byte, a word write all of it"""
    if reg is None or val is None or not 0 <= reg < 256:
        env["bad"] = True
        return
    w = env["words"]
    w[reg] = val & 0xffff if size == "w" else (w[reg] & 0xff00) | (val & 0xff)
    env["loaded"] = True
    env["late"] = env.get("late") or env.get("bound", False)   # written while the driver is bound


def install(env, values, size):
    """the scripts' register loops: register i gets values[i], as a word or a byte (size), or as
    __install_regs() in tmp401.sh decides, by the number of hex digits"""
    for i, t in enumerate(values or []):
        poke(env, i, num(t, hexdefault=True), size or ("w" if len(t) == 4 else "b"))
    if values is None:
        env["bad"] = True


def walk(text, env, arrs, funcs, cases, script, depth=0):
    """follow text in order, as bash would for the parts that matter here, keeping the chip's
    registers as i2c-stub would (env["words"]; loading i2c-stub clears them); append a case at
    each dotest"""
    for m in EVENT.finditer(text):
        if m.group("arr"):
            if "${!" not in m.group("av"):   # local x=("${!2}"): a runtest() parameter, already in env
                arrs[m.group("an")] = shlex.split(m.group("av"))
        elif m.group("scalar"):
            v = subst(m.group("sv").strip("'\""), env)
            if v is not None:          # a runtest() parameter ($1) is already in env
                env[m.group("sn")] = v
        elif m.group("loop"):
            install(env, arrs.get(env.get("@" + m.group("ln"), m.group("ln"))), m.group("lsz"))
        elif m.group("ident"):         # i2cset ... $i $i b, for i below the loop's bound
            bound = re.findall(r"-lt\s+(\d+)", text[:m.start()])
            for i in range(int(bound[-1]) if bound else 256):
                poke(env, i, i, m.group("idsz"))
        elif m.group("install"):
            install(env, arrs.get(env.get("@" + m.group("iarr"), m.group("iarr"))), m.group("isz") or "b")
        elif m.group("helper"):
            if "i2cset" in funcs.get(m.group("hf"), ""):
                install(env, arrs.get(env.get("@" + m.group("harr"), m.group("harr"))), None)
        elif m.group("set"):
            poke(env, num(m.group("reg")), num(m.group("val")), m.group("ssz") or "b")
        elif m.group("newdev") or m.group("inst"):
            env["chip"] = subst(m.group("nc") or m.group("dc"), env)
            env["addr"] = subst(m.group("na") or m.group("da"), env)
            env.update(bound=True, late=False)
        elif m.group("remove"):
            env["bound"] = False
        elif m.group("stub"):
            env.update(stub=m.group("sa").strip(), words=[0] * 256, loaded=False, bad=False, bound=False, late=False)
            if "chip_addr=" in env["stub"]:
                env["addr"] = subst(env["stub"].split("chip_addr=")[1].split()[0], env)
        elif m.group("dotest"):
            cases.append(case(script, env, arrs, m.group("dattrs"), m.group("dvals"), "-p" in m.group("dopts")))
        elif m.group("call") and depth == 0 and "runtest" in funcs:
            args = shlex.split(m.group("cargs"))
            sub = {k: v for k, v in env.items() if not k.startswith("@")}
            body = funcs["runtest"]
            for lm in re.finditer(r"local\s+(\w+)=(?:\(\"\$\{!(\d+)\}\"\)|\"?\$\{?(\d+)\}?\"?)", body):
                i = int(lm.group(2) or lm.group(3)) - 1
                if i < len(args):
                    if lm.group(2):
                        sub["@" + lm.group(1)] = args[i].replace("[@]", "")
                    else:
                        sub[lm.group(1)] = args[i]
            walk(body, sub, arrs, funcs, cases, script, depth + 1)
            env.update({k: sub[k] for k in ("words", "loaded", "bad", "stub", "bound", "late") if k in sub})   # one shell, one chip


def case(script, env, arrs, attrs_name, vals_name, permissive):
    attrs = arrs.get(env.get("@" + attrs_name, attrs_name))
    vals = arrs.get(env.get("@" + vals_name, vals_name))
    c = dict(script=script, chip=env.get("chip"), addr=env.get("addr") or env.get("i2c_addr"),
             stub=env.get("stub", ""), permissive=permissive, late=env.get("late", False))
    problems = []
    if not attrs or not vals or len(attrs) != len(vals):
        problems.append("attributes and values do not pair up")
    if not env.get("loaded"):
        problems.append("no register image")
    if env.get("bad"):
        problems.append("a register write it cannot read")
    if c["chip"] is None or c["addr"] is None:
        problems.append("no chip name or address")
    if any(w in c["stub"] for w in ("bank", "functionality")):
        problems.append(f"i2c-stub options Ferry's chip does not model: {c['stub']}")
    c.update(attrs=attrs, vals=vals, problems=problems)
    if not problems:
        c["addr"] = int(c["addr"], 16)
        # i2c-stub's width=8 (max16065.sh): 8-bit registers, a word read spanning two of them, as Ferry's
        # byte chip; else Ferry's stub chip, whose image holds each word little-endian
        c["mode"] = "byte" if "width=8" in c["stub"] else "stub"
        c["image"] = (bytes(w & 0xff for w in env["words"]) if c["mode"] == "byte"
                      else bytes(b for w in env["words"] for b in (w & 0xff, w >> 8)))
    return c


def parse_script(path):
    text = strip_comments(path.read_text(errors="replace"))
    funcs = functions(text)
    top = re.sub(r"^(\w+)\s*\(\)\s*\n?\{\n.*?\n\}", "", text, flags=re.M | re.S)
    cases = []
    walk(top, dict(words=[0] * 256, loaded=False, bad=False), arrays(text), funcs, cases, path.stem)
    return cases


def driver_file(c):
    """the judged driver whose id table names the case's chip, preferring the script's own"""
    files = sorted({d["file"] for d in DRIVERS.values()}, key=lambda f: f != c["script"])
    for f in files:
        src = next(LINUX_DRIVERS.glob(f"*/{f}.c"), None) or next(LINUX_DRIVERS.glob(f"*/*/{f}.c"), None)
        if src and re.search(r'\{\s*"' + re.escape(c["chip"]) + r'"', src.read_text(errors="replace")):
            return f
    return None


def base_driver(f):
    return next({**d} for d in DRIVERS.values() if d["file"] == f)


def expected(files, c):
    """the script's checks on one side's files: [(attribute, got, expected)] that fail, and the
    files dotest() would call unexpected. Attributes live in the hwmon directory, or for older
    drivers on the I2C client (common.sh getbasedir())."""
    where = "hwmon" if "hwmon/name" in files else "client"
    got = {k.split("/", 1)[1]: v.replace("\\n", "\n").rstrip("\n") for k, v in files.items()
           if k.startswith(where + "/") and "/" not in k.split("/", 1)[1]}
    bad = []
    for a, v in zip(c["attrs"], c["vals"]):
        if a not in got:
            bad.append((a, "(absent)", v))
        elif got[a] != v and not (c["permissive"] and a.endswith("_input")) and not got[a].startswith("!E13"):
            bad.append((a, got[a], v))
    extra = sorted(set(got) - set(c["attrs"]) - KNOWN - ({"name"} if where == "client" else set()))
    return bad, extra


def run_case(c):
    drv = {**base_driver(c["file"]), "addr": c["addr"], "mode": c["mode"]}
    drv.pop("more", None)
    drv["pins"] = {}
    to_qnx(write_states({c["addr"]: [c["image"]]}, STATES))
    with ThreadPoolExecutor(2) as pool:
        lx = pool.submit(run, ["colima", "ssh", "--", "sudo", "sh"], linux_script(c["chip"], drv, 1, STATES))
        qx = pool.submit(run, [str(REPO / "env/qnx-ssh.sh"), "sh"], qnx_script(c["chip"], drv, 1))
        lr, qr = parse(lx.result()).get(0), parse(qx.result()).get(0)
    if not lr or not qr:
        return dict(ran=False)
    diffs, cls = compare(lr, qr)
    lbad, lextra = expected(lr[0], c)
    qbad, qextra = expected(qr[0], c)
    return dict(ran=True, probe=lr[0].get("probe", "").replace("\\n", ""), cls=cls, diffs=diffs,
                explained=linux_bug(drv, diffs) if cls == "differ" else [],
                linux_fails=lbad, qnx_fails=qbad, linux_unexpected=lextra, qnx_unexpected=qextra,
                checked=len(c["attrs"]), linux=lr[0], bus=len(lr[1]))


HWMON_TYPE = {"temp": "T", "fan": "F", "in": "I", "curr": "C", "power": "P", "pwm": "PWM", "humidity": "H", "energy": "E"}


def why(c, attr, got, exp):
    """why a check fails on both sides alike: the test expects a later driver than v6.8, a value
    that comes from an x86 CPU, or an i2c-stub that remaps registers; else the value differs"""
    if attr == "vrm" or re.fullmatch(r"cpu\d+_vid", attr):
        return "from the CPU: the test ran on x86"
    if got == "(absent)":
        src = (next(LINUX_DRIVERS.glob(f"*/{c['file']}.c"), None) or next(LINUX_DRIVERS.glob(f"*/*/{c['file']}.c"))).read_text()
        m = re.fullmatch(r"([a-z]+)\d+_(\w+)", attr)
        flag = f"HWMON_{HWMON_TYPE.get(m.group(1), '?')}_{m.group(2).upper()}" if m else f"HWMON_C_{attr.upper()}"
        if attr not in src and flag not in src:
            return "not in v6.8's driver"
        return "not shown in this state"
    if re.fullmatch(r"-?\d+", got) and re.fullmatch(r"-?\d+", exp) and int(got) == int(exp):
        return "the same number, printed another way"
    if c["script"] == "ina238" and re.fullmatch(r"-?\d+", got) and abs(int(got) - int(exp)) == 1:
        return "v6.8 truncates where mainline rounds (DIV_S64_ROUND_CLOSEST, 0d9f596)"
    if "regmap_" in c["stub"]:
        return "the test's i2c-stub remaps registers"
    if c.get("late"):
        return "the test writes registers after the driver binds"
    return "a different value"


def summarize(cases):
    """give each failed check its reason (why()) and print the totals"""
    ran = [c for c in cases if c.get("ran")]
    for c in ran:
        c["reasons"] = {a: why(c, a, got, exp) for a, got, exp in c["linux_fails"]}
        c["explained"] = linux_bug(base_driver(c["file"]), c["diffs"]) if c["cls"] == "differ" else []
    same = sum(c["cls"] == "same" or bool(c.get("explained")) for c in ran)
    checks = sum(c["checked"] for c in ran)
    lpass = checks - sum(len(c["linux_fails"]) for c in ran)
    qpass = checks - sum(len(c["qnx_fails"]) for c in ran)
    alike = sum(c["linux_fails"] == c["qnx_fails"] for c in ran)
    reasons = {}
    for c in ran:
        for r in c["reasons"].values():
            reasons[r] = reasons.get(r, 0) + 1
    print(f"{len(ran)} cases from {len({c['script'] for c in ran})} scripts: QNX the same as Linux in {same} "
          f"(explained: {', '.join(e for c in ran for e in c.get('explained', [])) or 'none'})")
    print(f"the scripts' checks: {checks}; Linux passes {lpass}, QNX passes {qpass}; the same checks fail on both "
          f"sides in {alike} of {len(ran)} cases")
    for r, n in sorted(reasons.items(), key=lambda x: -x[1]):
        print(f"  {n:4} fail on both sides: {r}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("scripts", nargs="*")
    ap.add_argument("--list", action="store_true", help="parse only: list the cases and why any are skipped")
    ap.add_argument("--summary", action="store_true", help="summarize the saved results again; run nothing")
    a = ap.parse_args()
    if a.summary:
        cases = json.loads(OUT.read_text())["cases"]
        summarize(cases)
        OUT.write_text(json.dumps(dict(source=SOURCE, cases=cases), indent=1, default=str))
        return 0
    paths = [MT / "scripts" / f"{s}.sh" for s in a.scripts] or sorted((MT / "scripts").glob("*.sh"))
    cases = []
    for p in paths:
        if p.stem in ("common", "runall") or p.stem.endswith("-real"):
            continue        # -real scripts drive a chip on a real bus; common/runall are helpers
        for c in parse_script(p):
            if not c["problems"]:
                c["file"] = driver_file(c)
                if not c["file"]:
                    c["problems"].append("no judged driver has this chip in its id table")
            cases.append(c)
    ok = [c for c in cases if not c["problems"]]
    print(f"{len(cases)} cases in {len({c['script'] for c in cases})} scripts; {len(ok)} to run")
    if a.list:
        for c in cases:
            print(f"  {c['script']:12} {str(c['chip']):12} {c.get('file') or '':10} "
                  + ("; ".join(c["problems"]) or f"0x{c['addr']:02x} {len(c['attrs'])} attributes"))
        return 0
    for c in ok:
        c.update(run_case(c))
        state = "same" if c.get("cls") == "same" else c.get("cls", "did not run")
        print(f"  {c['script']:12} {c['chip']:12} linux=qnx: {state:8} expected: linux {c['checked'] - len(c.get('linux_fails', []))}"
              f"/{c['checked']}, qnx {c['checked'] - len(c.get('qnx_fails', []))}/{c['checked']}")
    for c in cases:
        c.pop("image", None)
    if a.scripts and OUT.exists():     # a few scripts again: keep the saved results of the others
        run_now = {c["script"] for c in cases}
        cases = [c for c in json.loads(OUT.read_text())["cases"] if c["script"] not in run_now] + cases
    summarize(cases)
    OUT.write_text(json.dumps(dict(source=SOURCE, cases=cases), indent=1, default=str))
    print(f"saved {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
