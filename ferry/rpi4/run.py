#!/usr/bin/env python3
"""Boot ifs-ferry-rpi4.bin on QEMU's simulated Raspberry Pi 4 (-M raspi4b), with chip models
written by QEMU's developers on BSC1, set each model's values over QMP, and print what Ferry's
drivers read through QNX's BSP I2C driver.  Runs on the Mac:  ferry/rpi4/run.py

QEMU's models clear their values on reset, so QEMU starts paused (-S), the values are set with
qom-set, and only then does the guest run.
"""
import json, os, re, socket, subprocess, sys, time

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "env", "out", "rpi4")
TIMEOUT_S = int(os.environ.get("FERRY_RPI4_TIMEOUT", "300"))

# QEMU model, I2C address, values to set (QEMU's own property names and units)
CHIPS = [
    ("tmp105",   0x48, {"temperature": 31250}),                       # millidegrees C
    ("tmp421",   0x4c, {"temperature0": 45125, "temperature1": 60500}),
    ("dps310",   0x77, {}),
    ("isl69260", 0x60, {"vin[0]": 1200, "vout[0]": 900, "temp1[0]": 45}),       # PMBus raw words
    ("max34451", 0x4e, {"vout[0]": 3300, "temperature[0]": 4500}),
    ("max31785", 0x52, {}),
]

# What each driver should report, from the value QEMU holds and the driver's own scaling.
# dps310 and max31785 have no settable value in QEMU: for them only binding is checked.
CHECKS = [
    ("tmp105",   "temp1_input", 31250, "31.25 C"),
    ("tmp421",   "temp1_input", 45063, "QEMU holds 45.125 C as 11551/256 C; the driver drops 4 status bits"),
    ("tmp421",   "temp2_input", 60438, "QEMU holds 60.5 C as 15487/256 C; the driver drops 4 status bits"),
    ("isl69260", "in1_input",   12000, "PMBus direct, R=2: 1200 x 10 mV"),
    ("isl69260", "in3_input",     900, "PMBus direct, R=3: 900 x 1 mV"),
    ("isl69260", "temp1_input", 45000, "PMBus direct, R=0: 45 C"),
    ("max34451", "in1_input",    3300, "PMBus direct, R=3: 3300 x 1 mV"),
    ("max34451", "temp1_input", 45000, "PMBus direct, R=2: 4500 x 0.01 C"),
]


def qmp(sock_path):
    s = socket.socket(socket.AF_UNIX)
    for _ in range(100):
        try:
            s.connect(sock_path)
            break
        except OSError:
            time.sleep(0.1)
    f = s.makefile("rw")
    f.readline()                                  # greeting

    def cmd(name, **args):
        f.write(json.dumps({"execute": name, "arguments": args}) + "\n")
        f.flush()
        while True:
            reply = json.loads(f.readline())
            if "return" in reply:
                return reply["return"]
            if "error" in reply:
                sys.exit(f"QMP {name} {args}: {reply['error']}")
    cmd("qmp_capabilities")
    return cmd


def main():
    dtb = os.path.join(OUT, "bcm2711-rpi-4-b.dtb")
    if not os.path.exists(dtb):
        sys.exit("missing env/out/rpi4/bcm2711-rpi-4-b.dtb: see ferry/rpi4/README.md")
    console = os.path.join(OUT, "console.log")
    sock = os.path.join(OUT, "qmp.sock")
    for f in (console, sock):
        if os.path.exists(f):
            os.remove(f)
    args = ["qemu-system-aarch64", "-M", "raspi4b", "-S",
            "-kernel", os.path.join(OUT, "ifs-ferry-rpi4.bin"), "-dtb", dtb,
            "-display", "none", "-monitor", "none", "-qmp", f"unix:{sock},server,wait=off",
            "-serial", "null", "-serial", f"file:{console}"]
    for model, addr, _ in CHIPS:
        args += ["-device", f"{model},id={model},bus=i2c-bus.1,address={addr:#x}"]
    qemu = subprocess.Popen(args, stderr=subprocess.DEVNULL)
    try:
        cmd = qmp(sock)
        for model, _, values in CHIPS:
            for prop, value in values.items():
                cmd("qom-set", path=f"/machine/peripheral/{model}", property=prop, value=value)
                print(f"QEMU  {model} {prop} = {value}")
        cmd("cont")
        deadline = time.time() + TIMEOUT_S
        text = ""
        while time.time() < deadline and "FERRY done" not in text and qemu.poll() is None:
            time.sleep(1)
            text = open(console, errors="replace").read().replace("\r", "")
    finally:
        qemu.kill()
    lines = [l[len("FERRY "):] for l in text.splitlines() if l.startswith("FERRY ")]
    if "done" not in lines:
        sys.exit("guest did not finish; see env/out/rpi4/console.log")
    files = {}                                    # sysfs path -> value
    for line in lines[:-1]:
        if line.startswith("probe "):
            print(line)
        elif "=" in line:
            path, value = line.split("=", 1)
            files[path] = value
    with open(os.path.join(OUT, "files.txt"), "w") as f:
        f.writelines(f"{p}={v}\n" for p, v in sorted(files.items()))
    by_name = {v: p.rsplit("/", 1)[0] for p, v in files.items() if p.endswith("/name")}
    bound = sum(1 for l in lines if l.startswith("probe ") and l.endswith(" bound"))
    failed = 0
    for model, name, want, why in CHECKS:
        got = files.get(f"{by_name.get(model)}/{name}")
        ok = got == str(want)
        failed += not ok
        print(f"{'ok ' if ok else 'BAD'} {model:9} {name:12} read {got}, expected {want} ({why})")
    print(f"{bound} of {len(CHIPS)} drivers bound; {len(CHECKS) - failed} of {len(CHECKS)} values as expected;"
          f" {len(files)} files read (all in env/out/rpi4/files.txt)")
    sys.exit(0 if bound == len(CHIPS) and not failed else 1)


if __name__ == "__main__":
    main()
