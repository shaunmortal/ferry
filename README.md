<h1 align="center">
  <a href="https://shaunmortal.github.io/ferry/results/ferry-report.html">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="ferry/docs/banner-dark.svg">
      <img src="ferry/docs/banner-light.svg" alt="Ferry: unmodified Linux drivers on QNX, checked byte by byte against Linux. Open source under GPL-2.0." width="900">
    </picture>
  </a>
</h1>

<p align="center"><b>Unmodified Linux sensor drivers on QNX 8.0, each in its own process, checked against Linux byte for byte on simulated I2C chips.</b></p>

<p align="center">
  <a href="https://youtu.be/mzWoYQmPygo"><img src="ferry/docs/demo.gif" alt="16 seconds of the demo video: on QNX 8.0, a Linux driver crashes, QNX's System Launch and Monitor restarts it and the other two drivers keep serving; then the result: 233 drivers, 11,650 random chip states, 0 unexplained differences" width="800"></a><br>
  <a href="https://youtu.be/mzWoYQmPygo"><b>▶ Watch the demo on YouTube</b></a> (2:58, with captions; the GIF above is 16 seconds of it)
</p>

| On QNX 8.0, each Linux driver gets | How | Shown on QNX 8.0 (QEMU), recorded output |
|---|---|---|
| **Its own process** | the driver, compiled unchanged against Ferry's shim, is a QNX resource manager that serves its sysfs files at their Linux paths (`ferry/shim/src/serve.c`) | `si7020 running as pid 917528`, `tsl2561 ... 917530`, `tmp102 ... 917531`: three drivers, three processes ([crash-demo.json](results/crash-demo.json)) |
| **A DDK bus** | it talks to a standard QNX I2C master driver built on the DDK's `libi2c-master` (`ferry/qnx/i2c-ferry.c`), through the standard `DCMD_I2C_*` devctls | every judged driver, over this bus; and bmp280, unchanged, on a second DDK bus driver: `probe bound`, 26.33 °C and 999.76 hPa, the chip model's values ([ddk-demo.json](results/ddk-demo.json)) |
| **SLM** | QNX's System Launch and Monitor runs the demo's drivers as components with `<SLM:repair>restart</SLM:repair>` (`ferry/tools/crash_demo.py`) | `Component 'tsl2561' (pid 917530) terminated by uncaught signal 11`, then `tsl2561 restarted: pid 917530 -> 1392665`; si7020 and tmp102 give a reading in every frame throughout ([crash-demo.json](results/crash-demo.json)). Repeated (`crash_demo.py --repeat 20`): 20 crashes, 20 `signal 11` lines in SLM's log, 20 restarts each serving again from a new process; si7020 and tmp102 answered 20 of 20 reads in between and kept their processes ([crash-repeat.json](results/crash-repeat.json)) |
| **Its own secpol type** | it may attach only its own sysfs files, in its own device directory; 3 types learned by `secpolgenerate`, 230 generated from the judge's runs (`ferry/tools/secpol_gen.py`) | `tmp102 in its own type: probe bound`; `tmp102 in si7020's type: probe failed ... Permission denied`; as root, unrestricted: bound ([secpol-demo](EVIDENCE.md#secpol-enforced)). |
| **No abilities after probe** | once bound, it denies and locks every ability itself (`drop_abilities()`, `ferry/shim/src/main.c`) | started as root on a plain QNX 8.0 image: `88 --L-` (all 88 denied for root and non-root, locked), still serving; a `sleep` from the same shell holds 86 ([abilities-demo.txt](results/abilities-demo.txt)) |
| **QNX messages, priority inheritance** | a sysfs read is a message to the driver's process, which runs at the reader's priority, raised to a waiting higher-priority reader's | `readers at 5 50: 9 samples of ferry-bh1750 serving the priority-5 reader, at 50`; the bus driver behind it at 5 and 50 too ([prio-demo.json](results/prio-demo.json)). |
**Each one switched off.** The same test, with the QNX piece and without it, on QNX 8.0 in QEMU. Counts only, no timing:

| QNX piece | Test | With it | Without it |
|---|---|---|---|
| SLM, `<SLM:repair>restart</SLM:repair>` | crash tsl2561 through its real Linux bug; does a new tsl2561 serve again within 20 s? | 20 of 20 ([crash-repeat.json](results/crash-repeat.json)) | 0 of 20: started the same way but not under SLM, it crashed (20 cores) and stayed down ([crash-noslm.json](results/crash-noslm.json)). Both ways, si7020 and tmp102 answered every read |
| Priority inheritance through the driver | priority-50 read of `ferry-bh1750` on CPU 0, priority-30 CPU hog on CPU 0: does the read end first? | 20 of 20 | 0 of 20, channel made `_NTO_CHF_FIXED_PRIORITY` ([inversion-demo.json](results/inversion-demo.json)) |
| A secpol type per driver | `ferry/secpol/attack.c`: 7 things a compromised driver might try | 5 of 7 refused, in tmp102's type and in tsl2561's: another driver's file, priority 100, I/O privileges, physical memory, a path outside its own | 0 of 7 refused, as root unrestricted ([secpol-attack.txt](results/secpol-attack.txt)) |
| The ability drop after probe | the same 7, on the plain image, after the driver's own `procmgr_ability()` call | 4 of 7 refused: the same as the type, except another driver's file | 0 of 7 refused ([abilities-demo.txt](results/abilities-demo.txt)) |

What neither stops: a signal from one root process to another, and priority up to 63, the most a process may take without the priority ability.

| | |
|---|---|
| **233** | unmodified Linux v6.8 I2C drivers on QNX 8.0, each its own process: 230 bind, 3 fail probe on both sides |
| **0** | unexplained differences between QNX and Linux in 11,650 random chip states: 11,291 byte for byte identical, 359 explained |
| **5** | fixes for Linux bugs the judge found, applied by the hwmon and IIO maintainers on 12 and 13 Dec 2026 (8 sent: 2 duplicated fixes already posted, 1 is in review) |
| **12&nbsp;of&nbsp;14** | bugs planted in Ferry's own shim that the judge caught |

**Try it:** [Watch the demo](https://youtu.be/mzWoYQmPygo) · [Open the report](https://shaunmortal.github.io/ferry/results/ferry-report.html) (in the browser, no QNX needed) ·
[Watch a driver crash and come back](https://shaunmortal.github.io/ferry/results/ferry-report.html#demo) · [Can the judge be trusted?](https://shaunmortal.github.io/ferry/results/ferry-report.html#bench) ·
[Bring your own driver](#use-it-your-linux-driver-on-qnx) · [Codelab](ferry/codelab/i2c-ddk-master/i2c-ddk-master.md) · [Limits](#limits-plainly)

<p align="center">
  <a href="https://shaunmortal.github.io/ferry/results/ferry-report.html"><img src="https://img.shields.io/badge/Report-open_in_browser-1a2ffb?style=for-the-badge&amp;labelColor=2b2e3a" alt="Open Ferry's report in the browser" height="36"></a>&nbsp;&nbsp;
  <a href="ferry/codelab/i2c-ddk-master/i2c-ddk-master.md"><img src="https://img.shields.io/badge/Codelab-a_QNX_I2C_driver_with_the_DDK-2b2e3a?style=for-the-badge&amp;labelColor=1a2ffb" alt="The codelab: write a QNX I2C bus driver with the DDK" height="36"></a>&nbsp;&nbsp;
  <a href="#what-the-judge-found"><img src="https://img.shields.io/badge/Linux-5_fixes_applied-2b2e3a?style=for-the-badge&amp;labelColor=4b5060" alt="Linux: 5 fixes applied by the maintainers" height="36"></a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/QNX-8.0-1a2ffb" alt="QNX 8.0">
  <img src="https://img.shields.io/badge/Linux-v6.8_drivers,_unmodified-2b2e3a" alt="Linux v6.8 drivers, unmodified">
  <a href="COPYING"><img src="https://img.shields.io/badge/license-GPL--2.0-2b2e3a" alt="License: GPL-2.0"></a>
</p>

> [!IMPORTANT]
> **The Linux maintainers have applied five fixes from Ferry.** Ferry's judge found the bugs; the fixes went to the kernel mailing lists, were reviewed there, and are now commits in the maintainers' own trees:
>
> | Driver | The bug | Applied by | The commit |
> |---|---|---|---|
> | adm1029 | every read of `fan1_min` or `fan2_min` reads past the driver's data (since 2007) | Guenter Roeck, hwmon maintainer, 12 Dec 2026 | [da769950efff](https://git.kernel.org/pub/scm/linux/kernel/git/groeck/linux-staging.git/commit/?h=hwmon&id=da769950efffad05ea688190a8c9ac920067bb53) · ["Applied."](https://lore.kernel.org/all/a2025198-e253-4c19-a218-ba0bafe28b9a@roeck-us.net/) |
> | lm93 | `prochot_interval` reads past its table into sysfs | Guenter Roeck, hwmon maintainer, 12 Dec 2026 | [06a514a3a800](https://git.kernel.org/pub/scm/linux/kernel/git/groeck/linux-staging.git/commit/?h=hwmon&id=06a514a3a8002195be545e99c5b9e9208a955e3e) · ["Applied."](https://lore.kernel.org/all/f25e1fe1-4d99-4788-86c3-90c8e49a1578@roeck-us.net/) |
> | tmp006 | `sampling_frequency` reads past a 5-row table into sysfs (marked for stable) | Jonathan Cameron, IIO maintainer, 13 Dec 2026 | [3f935fb14a2b](https://git.kernel.org/pub/scm/linux/kernel/git/jic23/iio.git/commit/?h=fixes-togreg&id=3f935fb14a2b970076cb918d840d1f016f73771f) |
> | tmp007 | the same bug, in its sister driver (marked for stable) | Jonathan Cameron, IIO maintainer, 13 Dec 2026 | [9bf459015f67](https://git.kernel.org/pub/scm/linux/kernel/git/jic23/iio.git/commit/?h=fixes-togreg&id=9bf459015f67f9b459538ed43d497e572d232c65) |
> | tsl2583 | the chip is powered with zeroed settings before probe loads its defaults | Jonathan Cameron, IIO maintainer, 13 Dec 2026 | [f00cabd35f89](https://git.kernel.org/pub/scm/linux/kernel/git/jic23/iio.git/commit/?h=fixes-togreg&id=f00cabd35f895687f355682e3e7b7328b996adde) |
>
> Applied means in the maintainer's tree; from there it goes to Linus Torvalds's tree with the maintainer's next pull request. Each commit is the patch in `ferry/upstream/` as sent: `git patch-id --stable` gives both the same id. The hwmon branch is rebased now and then, which gives its commits new ids (these are of 14 Dec 2026); the "Applied." mails and the patch-ids stay the same. Full commit ids, and how to check them with git alone: [ferry/upstream](ferry/upstream/README.md#applied-and-how-to-check-it). [All the findings](#what-the-judge-found)

**Contents:** [For judges](#for-judges) · [Use it](#use-it-your-linux-driver-on-qnx) ·
[What the judge found](#what-the-judge-found) · [Fault isolation](#fault-isolation) ·
[Can the judge be trusted?](#can-the-judge-be-trusted) · [Where it uses QNX](#where-it-uses-qnx) ·
[How far it reaches](#how-far-it-reaches) · [Limits](#limits-plainly) · [Run it](#run-it)

---

Every sensor on a QNX product needs a QNX driver, and Linux v6.8 already has 376 reviewed I2C
drivers in IIO and hwmon. Ferry takes those drivers (temperature, humidity, light, pressure,
magnetometers, accelerometers, ADCs, DACs, potentiometers) and runs them on QNX 8.0 without
changing a line:

- **One driver, one process.** Each driver is compiled against Ferry's shim into its own QNX
  program, `ferry-<driver>`. That program is a resource manager that serves the driver's sysfs
  files at the paths they have on Linux: `/sys/bus/iio/devices/iio:device0/in_temp_raw`,
  `/sys/class/hwmon/hwmon0/temp1_input`. A crash takes down one driver, not the system.
- **Same files, same bytes.** A judge loads the same random register contents into a simulated
  chip on Linux (a VM) and on QNX (QEMU), then compares every file the driver serves and every
  byte the driver puts on the I2C bus. On Linux it runs the same driver source, built as a
  module. No real hardware is involved yet. The nearest: on QEMU's simulated Raspberry Pi 4,
  QNX's own Pi 4 I2C driver (with a small patch for QEMU's model of the controller) takes the
  place of Ferry's bus, and six of the same driver programs, unchanged, read chip models written
  by QEMU's developers ([ferry/rpi4](ferry/rpi4/README.md), [Limits](#limits-plainly)).
- **Bugs fall out.** Random register contents drive the drivers down paths that real chips
  rarely take. Both sides run the same UBSAN checks (bounds, shift, bool, enum: the kernel's on
  Linux, gcc's on QNX), so an out-of-bounds read that UBSAN can see is reported at the same source line on both.
  Fixes for eight of these bugs went to Linux; the hwmon and IIO maintainers have applied five
  of them ([What the judge found](#what-the-judge-found)).

![How Ferry works: the same Linux v6.8 driver source runs as a kernel module on Linux and as its own resource-manager process on QNX 8.0; both buses share one chip model, and a judge compares every sysfs file, every I2C byte and every UBSAN report.](ferry/docs/how-it-works.svg)

## For judges

**Entry:** QNX Global Hackathon 2026, **Low-level Software** category. For the bonus prizes: the
codelab [Write a QNX 8.0 I2C bus driver with the DDK, and test it with no hardware](ferry/codelab/i2c-ddk-master/i2c-ddk-master.md)
(Best Codelab: a driver for a simulated sensor first, then one for the Raspberry Pi 4's I2C controller, its
registers and its interrupt, on QEMU's model of the board; every output from a run of its steps,
[run record](ferry/codelab/i2c-ddk-master/runs/2026-12-14.md)), and
[where Ferry uses QNX](#where-it-uses-qnx): resource managers, the I2C DDK, SLM, secpol and more
(Best use of QNX-specific Technologies).

**In one sentence:** Ferry runs Linux v6.8 I2C sensor drivers on QNX 8.0 without changing a line,
one restartable process each, and checks every file they serve and every byte they put on the bus
against the same drivers on Linux. Across the judge and its write-back pass, 556,422 sysfs results and 1,859,585 I2C transactions compared, Linux against QNX, one by one.

**See it without QNX (one file, works offline):** download `results/ferry-report.html` (on GitHub,
"Download raw file") and open it in a browser.

**Check it without QNX (a few seconds, Python 3.12 or later and git):** the checks [CI](.github/workflows/ci.yml)
runs on every push, from the repository root. The QNX runs themselves need the licensed SDP
([Run it](#run-it)); these check everything built from their stored results.

```sh
python3 ferry/tools/test_judge.py     # the judge's own logic
python3 ferry/tools/summary.py        # the totals on this page and in EVIDENCE.md, from the stored results
python3 ferry/tools/report.py && python3 ferry/tools/figures.py
git diff --exit-code results/ferry-report.html ferry/docs   # the report and the charts rebuild byte for byte
```

**Where the code is** (the rest of `ferry/` is Linux's source, generated files and results):

| Path | What it is |
|---|---|
| `ferry/shim/src/` (9 files) | Linux's driver APIs written for QNX: I2C, regmap, IIO, hwmon, runtime PM, workqueues. `serve.c` is the resource manager that serves sysfs; `main.c` is the process |
| `ferry/shim/include/ferry/` | their declarations; the one-line `linux/*.h` headers only let a driver's `#include` lines compile unchanged |
| `ferry/qnx/i2c-ferry.c` | the QNX bus: an I2C master driver on the DDK (`libi2c-master`) |
| `ferry/linux/ferry_i2c.c` | the same bus on Linux, a kernel module |
| `ferry/chip/fchip.c` | the simulated chip, one source built into both buses |
| `ferry/tools/judge.py`, `bench.py`, `report.py` | the judge, the tests of the judge, the report |
| `ferry/tools/secpol_gen.py`, `ferry/secpol/` | the secpol types (`ferry-judge.secpol` is generated) |

**Follow one driver, end to end** (tmp102, a temperature sensor):

| Step | Where |
|---|---|
| Linux's source, not a line changed | `ferry/third_party/linux/drivers/hwmon/tmp102.c` |
| Its QNX program, `ferry-tmp102`: that source compiled against the shim | `ferry/shim/Makefile` (`env/run.sh ferry/shim/build.sh`) |
| Its secpol type, `ferry_tmp102_t`: its own files, in `/sys/class/hwmon/hwmon0` and `/sys/bus/i2c/devices/1-0048` | `ferry/secpol/ferry-drivers.secpol` |
| Judged against Linux on 50 random chip states: all 50 the same, every file and every bus byte | `results/judge/tmp102.json`; again with `python3 ferry/tools/judge.py tmp102 -n 50` (needs the SDP) |
| In the report | tmp102 in the Drivers list |
| Running beside two other drivers under SLM, one of which crashes | the fault-isolation demo (`ferry/tools/crash_demo.py`) |

![Ferry's report: on the left, the drivers that are not identical in every state, each with its 50 states as a strip; in the middle, tmp006 on Linux and on QNX, state by state. Both UBSANs flag the same line; Linux's sysfs shows the memory read past the table, QNX shows 0. The findings column links each fix sent upstream and marks those the maintainers applied.](ferry/docs/report.png)

1. **Drivers:** each row's strip is the driver's 50 random chip states (light grey: the same on
   both sides; dark grey: differ only in repeated readings; amber: undefined behaviour, caught by
   both UBSANs, or QNX's zero-length writes; red: differ). Pick one for every file and every I2C
   transaction, Linux and QNX side by side.
2. **Findings**: Linux v6.8 bugs in thirteen drivers and the IIO core (eleven of the drivers still
   in torvalds/master), one QNX behaviour, and the bugs found in Ferry itself.
3. **Can the judge be trusted?** (a tab at the top, or `ferry-report.html#bench`): Linux against Linux, no chip,
   write-back, planted bugs, soak, and one application printing the same readings on both systems.
4. **Fault isolation** (the next tab, or `ferry-report.html#demo`): a v6.8 kernel bug kills one driver;
   QNX's SLM restarts it while the other two keep serving. Recorded on QNX.
5. **Bring your own driver:** [four steps](#use-it-your-linux-driver-on-qnx), or a step-by-step [codelab](ferry/codelab/linux-i2c-drivers-on-qnx/linux-i2c-drivers-on-qnx.md)
   takes one driver from Linux to QNX and judges it.

This page is the short version. Every table, number and caveat behind it is in
[EVIDENCE.md](EVIDENCE.md).

## Use it: your Linux driver on QNX

What a QNX developer does with Ferry, from a Linux driver to readings on QNX:

1. **Check that it builds.** `python3 ferry/tools/reach.py` lists every I2C driver in v6.8's IIO and
   hwmon and says whether it builds against the shim, or what it needs first.
2. **Add it.** Copy its source, unchanged, under `ferry/third_party/linux/drivers/<subsystem>/` and
   add one line to `DRIVERS` in `ferry/tools/judge.py`: its I2C id, its address, its register
   layout, and any chip-ID bits its probe checks.
3. **Check it.** `python3 ferry/tools/judge.py <driver> -n 50` runs it on Linux and on QNX against the
   same random chip states; `python3 ferry/tools/report.py` shows every difference, file by file
   and byte by byte.
4. **Run it.** On the target it is one program, `ferry-<driver> -b /dev/i2cN -a <address>`, which
   serves the driver's files at their Linux paths. Put it under SLM with its own secpol type (the
   [codelab](ferry/codelab/linux-i2c-drivers-on-qnx/linux-i2c-drivers-on-qnx.md) walks through it),
   and read it with anything that reads Linux sysfs: `ferry/tools/ferry-sensors.c`, built once for
   each system, prints the same readings on both ([details](EVIDENCE.md#one-application-both-systems)).

On the target, a driver is one command, and the readings come out as they do on Linux:

```sh
ferry-si7020 -b /dev/i2c9 -a 0x40 -n si7020 &   # the Linux driver, as its own QNX process
ferry-sensors                                  # any program that reads Linux sysfs
```

With si7020, tmp102 and bh1750 running, `ferry-sensors` prints this on QNX 8.0, and the same
bytes on Linux ([results/sensors-demo.json](results/sensors-demo.json)):

```
tmp102-hwmon0
  temp1                             +23.500 C

1-0040-iio:device0
  in_humidityrelative               +44.998 %RH
  in_temp                           +24.228 C

bh1750-iio:device1
  in_illuminance                   +300.000 lux
```

## What the judge found

Linux v6.8 bugs that random chip states reached. Where UBSAN can see the bug, Linux's and QNX's
both report it at the same line. "Still in torvalds/master" was checked on 10 and 11 Dec 2026;
each fix was checked on Linux against a simulated chip, not on hardware.

| Bug | Driver | Upstream |
|---|---|---|
| `sampling_frequency` reads past a 5-row table into sysfs | tmp006, tmp007 | fixes applied by the IIO maintainer to iio.git's fixes branch, 13 Dec 2026, marked for stable ([v1](https://lore.kernel.org/all/20261211202328.70660-1-ayushkumar2.0ds@gmail.com/), [v2](https://lore.kernel.org/all/20261212163050.98529-1-ayushkumar2.0ds@gmail.com/)) |
| the chip is powered with zeroed settings before probe loads its defaults | tsl2583 | fix applied by the IIO maintainer to iio.git's fixes branch, 13 Dec 2026 ([v1](https://lore.kernel.org/all/20261211202731.72090-1-ayushkumar2.0ds@gmail.com/), [v2](https://lore.kernel.org/all/20261212163144.98636-1-ayushkumar2.0ds@gmail.com/)) |
| every read of `fan1_min` or `fan2_min` reads past the driver's data (since 2007) | adm1029 | fix applied by the hwmon maintainer, 12 Dec 2026 ([patch](https://lore.kernel.org/all/20261211202751.72157-1-ayushkumar2.0ds@gmail.com/), ["Applied."](https://lore.kernel.org/all/a2025198-e253-4c19-a218-ba0bafe28b9a@roeck-us.net/)) |
| unbalanced regulator disable at unbind | ads1100 | fix sent 11 Dec 2026, reworked as the IIO maintainer asked; v2 sent 13 Dec 2026 ([v1](https://lore.kernel.org/all/20261211202724.72070-1-ayushkumar2.0ds@gmail.com/), [v2](https://lore.kernel.org/all/20261213033613.14295-1-ayushkumar2.0ds@gmail.com/)) |
| `prochot_interval` reads past its table into sysfs | lm93 | fix applied by the hwmon maintainer, 12 Dec 2026 ([patch](https://lore.kernel.org/all/20261211202757.72180-1-ayushkumar2.0ds@gmail.com/), ["Applied."](https://lore.kernel.org/all/f25e1fe1-4d99-4788-86c3-90c8e49a1578@roeck-us.net/)) |
| `sampling_frequency` reads past its table, where UBSAN cannot see (since 2014) | hmc5843 | fix sent, a duplicate: another fix was posted the same week ([thread](https://lore.kernel.org/all/20261211202737.72111-1-ayushkumar2.0ds@gmail.com/)) |
| `sampling_frequency` reads before its table | adxl313 | fix sent, a duplicate: Lee Jones's fix is already in the IIO tree ([thread](https://lore.kernel.org/all/20261211202743.72134-1-ayushkumar2.0ds@gmail.com/)) |
| `temp3_auto_pwm_min` reads past a 2-row array | lm93 | still in torvalds/master |
| a shift by a chip value, undefined at 32 or more | isl29501, w83773g, lm25066 | still in torvalds/master |
| a negative temperature comes back as a read error | dps310 | fixed after v6.8 (9dd6b32e76ff) |
| `vrm` reads the I2C client as the driver's data | lm87 | fixed after v6.8 (5b51ff0887b9) |
| a NULL callback: would oops a v6.8 kernel (reasoned, not run); one restarted process on QNX | IIO core (tsl2561) | fixed after v6.8 (c4ec8dedca96) |

The judge also found six bugs in Ferry itself (counting regmap's two cache gaps) and one in the
judge, Linux's own unit tests one more in Ferry, all fixed, and one QNX 8.0 behaviour: a zero-length I2C write is answered `EOK` but never reaches the bus driver. File, line
and evidence for each: [EVIDENCE.md](EVIDENCE.md#what-the-judge-found).

## Fault isolation

![Recorded on QNX 8.0 by crash_demo.py: si7020, tmp102 and tsl2561 run under SLM, each in its own process and secpol type. One read that reaches the v6.8 IIO core's NULL callback kills tsl2561; SLM logs signal 11 and restarts it, and the other two keep serving.](ferry/docs/fault-isolation.png)

The demo's tsl2561 process (`ferry-tsl2563-v6.8`) is built with the IIO core as v6.8 shipped it;
the shim otherwise carries the later fix, c4ec8dedca96. In a v6.8 kernel that call through NULL
would be a kernel oops (reasoned from the fix, not run here). Under Ferry it ends one process: SLM
logs the signal and restarts the driver, and the other two keep serving. `python3 ferry/tools/crash_demo.py`
records it on QNX; the report replays the recording. `crash_demo.py --repeat 20` crashes it 20
times, pausing 7 s after each restart: SLM logged signal 11 and restarted it 20 times, it served again from a new process
each time, and si7020 and tmp102, read once after each crash, answered all 20 times from the same
processes they had at the start ([results/crash-repeat.json](results/crash-repeat.json); counts only, no timing). `crash_demo.py --no-slm 20` is the control: tsl2561 started 20 times the same way, in its own type, but not under SLM. It crashed 20 times (20 cores) and came back 0 times in 20 s each, while si7020 and tmp102 answered all 400 reads ([results/crash-noslm.json](results/crash-noslm.json)).

## Can the judge be trusted?

A judge that finds no difference proves nothing until it is shown to find one.
`ferry/tools/bench.py` tests the judge itself. Correctness only: nothing is timed.

![Bugs planted in Ferry's shim, one at a time, and how many of the judged drivers that use the broken code then differed from Linux: 12 of the 14 caught; the unchanged shim, run the same way, differs on none of 232 drivers.](ferry/docs/planted-bugs.svg)

- **Planted bugs:** 12 of 14 caught. No judged state prints a FRACTIONAL value between -1 and 0,
  and a `msleep()` that does not sleep changes only how often a driver polls, which the judge
  counts as timing on purpose. An earlier run of the unchanged shim had one ak8975 state differ,
  in timing only (its autosuspend fired between two reads).
- **Linux against Linux:** 11,566 of 11,650 states identical when Linux runs them a second time;
  the other 84 differ only in polling, or in hmc5843's out-of-bounds read.
- **No chip:** with nothing at its address, all 233 drivers the same on both sides (lm63 in
  repeats only), errno for errno.
- **Write-back:** each writable file written with what it reads: 22,098 writes, 2320 of 2330
  states the same or explained. The 10 that differ are lm63's, and Linux's lm63 differs from
  itself the same way.
- **Soak:** 12,400 reads a side, 4 readers at once, 10 restarts a driver: no process died, no
  sanitizer report.
- **The hwmon maintainer's tests** ([module-tests](https://github.com/groeck/module-tests)), read
  as data: 93 chips; of the scripts' 2,691 checks, Linux v6.8 passes 2,529 and QNX the same 2,529.
- **Linux's own unit tests**, unmodified on QNX: IIO value formatting (KUnit, 6 of 6), `GENMASK`
  (KUnit, 3 of 3) and `kstrto*` (477 strings). They found a rounding bug in Ferry that no judged
  state reached, now fixed.

Tables, first differences and the reason for every failing check:
[EVIDENCE.md](EVIDENCE.md#can-the-judge-be-trusted).

## Where it uses QNX

**Why QNX is the right place for Linux drivers:** on Linux a driver runs inside the kernel, so the v6.8
IIO bug above would be a kernel oops. On QNX the same code is one user process among many: it can crash
without touching the rest of the system, SLM restarts it, its secpol type limits what it may
reach, and once probe is done it gives up its abilities. A real-time control loop on the same system does
not share an address space with any sensor driver.

Ferry's shim is where a Linux driver meets QNX: each kernel interface the driver calls is answered
by a QNX mechanism. A sysfs file is a pathname that the driver's resource manager serves;
`i2c_transfer()` is a `DCMD_I2C_SEND` or `DCMD_I2C_RECV` devctl to a DDK bus driver
(`ferry/shim/src/i2c.c`); the kernel's one address space is one process per driver; an oops is a
crashed process that SLM restarts; a read in the reader's context is a message served at the
reader's priority; and the kernel's privilege is a secpol type and the abilities the driver gives up
after probe.

| QNX technology | What Ferry does with it |
|---|---|
| **Resource managers** | every sysfs file of every driver is served by that driver's own process, at its Linux path (`ferry/shim/src/serve.c`) |
| **I2C DDK** | the bus is a standard QNX I2C master driver (`libi2c-master`), so drivers use the standard `DCMD_I2C_*` devctls and on a board only the bus process should change (not tried yet). A second DDK bus driver, written by us on 9 Dec 2026 for Parole, an earlier prototype in this hackathon, carries bmp280 unchanged ([details](EVIDENCE.md#another-bus-the-same-driver)). On QEMU's simulated Raspberry Pi 4, QNX's own RPi4 BSP I2C driver carries six of the judged drivers to chip models written by QEMU's developers, all reading the values set there ([details](ferry/rpi4/README.md)) |
| **SLM** | in the fault-isolation demo, runs each of three drivers as a component with `<SLM:repair>restart</SLM:repair>` and restarts the one that crashes (`ferry/tools/crash_demo.py`); the judge and bench start drivers with `on` |
| **secpol** | each driver runs in its own type, which may attach only its own sysfs file names, in its own device directory (see [Limits](#limits-plainly)). All 233 types enforced; 232 drivers judged again, each in its own restricted type, with the write-back pass (lm63 left out: its write-back differs on Linux too): the same as Linux or explained, as before, after re-running the drivers whose full run differed in timing only (ak8975 in the latest run; adm1026 and lidar-lite-v2 in the first) ([details](EVIDENCE.md#secpol-enforced)) |
| **Message passing, priority inheritance** | a sysfs read is a message to the driver's process, which runs at the reader's priority, raised to a waiting higher-priority reader's; so does the bus driver behind it ([details](EVIDENCE.md#priorities-kept-through-the-driver)). Without it, a driver would be a priority inversion: `python3 ferry/tools/inversion_demo.py` makes the driver's channel with `_NTO_CHF_FIXED_PRIORITY` (`ferry_dispatch()` in `ferry/shim/src/serve.c`), and a priority-50 read then waits behind a priority-30 CPU hog in 20 of 20 trials, against 0 of 20 as Ferry runs |
| **procmgr abilities** | once probe is done, the shim denies and locks every ability, for root and non-root (`drop_abilities()` in `ferry/shim/src/main.c`): on a plain QNX 8.0 image, `ferry-tmp102` started as root then holds none of the 88 abilities QNX lists and keeps serving, while a `sleep` from the same shell holds 86 ([output](results/abilities-demo.txt)). The demos' image runs `secpolgenerate`, which has already locked every process's abilities, so there the driver's secpol type is what limits it: 13 of the 88, the other 75 denied and locked (`pidin -p ferry-tmp102 abilities`; [details](EVIDENCE.md#secpol-enforced)) |
| **Interrupts, device registers** | the codelab's second DDK bus driver, `ferry/codelab/i2c-ddk-master/i2c-bsc.c`, drives the Raspberry Pi 4's BSC I2C controller: its registers through `mmap_device_io()`, its interrupt through `InterruptAttachThread()` and `InterruptWait()` with a `TimerTimeout()`, on QEMU's model of the Pi 4 (`-M raspi4b`), not on a board |

secpol, enforced (`python3 ferry/tools/secpol_demo.py`): the same program binds in its own type
and as root, and is refused in another driver's.

```
si7020 in its own type           probe bound   read 6684
tmp102 in its own type           probe bound   read 23500
tmp102 in si7020's type          probe failed  ferry: cannot serve /sys/bus/i2c/devices/1-0048/name: Permission denied
tmp102 as root (unrestricted)    probe bound   read 23500
```

**Why it matters:** cars, factory machines, robots and medical devices carry many small I2C
sensors. Each sensor on a QNX product needs a QNX driver, so teams port or rewrite drivers that
already exist, reviewed, in Linux: v6.8 has 376 I2C drivers in IIO and hwmon alone. Ferry runs the
Linux driver as it is, and gives evidence, state by state, that it does on QNX what it does on
Linux.


## How far it reaches

![256 of Linux v6.8's 371 single-file I2C drivers in IIO and hwmon build and link against Ferry's shim unchanged: 232 judged against Linux, 24 not judged; 24 more compile but need a function the shim lacks, and 91 stop at compile time.](ferry/docs/reach.svg)

Building is not working: only the judge shows that a driver behaves as on Linux. What stops the
rest is spread thin: no missing piece stops more than four drivers
([details](EVIDENCE.md#how-far-it-reaches)).

How to bring one over is under [Use it](#use-it-your-linux-driver-on-qnx).

## Limits, plainly

- No real hardware. The chips are simulated (one chip model, the same code on both sides) and the
  target is QEMU. Because both sides share the model, a bug in it can hide a difference but cannot
  cause one; two checks do not use it at all: six drivers on chip models written by QEMU's developers
  (below), and Linux's own unit tests ([Can the judge be trusted?](#can-the-judge-be-trusted)). Drivers use the standard QNX I2C devctls, so on a board only the bus process
  should change. A second, separately written DDK bus driver carries bmp280 unchanged. The
  nearest to a board: QEMU's simulated Raspberry Pi 4 with QNX's RPi4 BSP, where six drivers
  bind to chip models written by QEMU's developers, through QNX's I2C driver with a small patch
  for QEMU's model of the controller ([ferry/rpi4](ferry/rpi4/README.md)). No board has been
  tried. On a board, hih6130 and hs3001 would not work as they are: their
  measurement request is a zero-length write, which QNX 8.0's I2C framework never passes to the
  bus driver.
- Correctness only. Ferry publishes no timing or performance figures.
- "Explained" covers four classes, defined in [EVIDENCE.md](EVIDENCE.md#results): 112 states
  "repeats only" (a different number of polls, as Linux shows against itself in 76 states), 147
  "after UB both caught" (61 of them hmc5843's and lm87's, two named Linux bugs UBSAN cannot see),
  and 100 zero-length writes (the QNX behaviour above).
- Three judged drivers never bind, on either side: adxl345 (no firmware match data for a
  `new_device` client), sps30 (its CRC fails on random contents) and lineage_pem (needs SMBus
  block reads, like the PMBus drivers not judged). Their 150 states compare probe's failure only;
  11,280 of the 11,650 states bound.
- Two planted bugs escape the judge (see above). 24 drivers that build are not judged
  ([Notes](EVIDENCE.md#notes)).
- secpol: the rules of the crash demo's three drivers were learned by `secpolgenerate`; those of
  the other 230 are generated from the file names the judge saw each driver serve, in the
  directory it gets when judged alone (`iio:device0`, `hwmon0`); a type may attach nothing else.
  A board running several drivers numbers them in start order, so its rules must name each
  driver's directory there, as the crash demo's three learned types do. One file two of those
  three may both attach: `iio:device0/name`, si7020's on the demo board, because tsl2561 is also
  judged alone, as `iio:device0`. Two drivers that probe at the same instant can take the same
  device number; SLM starts them one after another (`<SLM:depend>`).
- Licence: the drivers are GPL-2.0, and so is each `ferry-<driver>` program, which links them with
  the shim. Other programs reach a driver only through its files and QNX messages, as with any
  other process.

## Run it

Tested on one host only: a Mac with Apple Silicon (M1, macOS 27). The QNX build runs in a Linux x86_64
container, the QNX target in QEMU, and the judge's Linux reference in Colima's VM. Other hosts: not tried.

| You need | The version we used | Where from |
|---|---|---|
| QNX SDP 8.0 | SDP 8.0, its gcc 12.2.0, and the packages `env/qsc-setup.sh` installs | a myQNX account with the free non-commercial licence, and the QNX Software Center installer for Linux hosts, `qnx-setup-*-linux.run`, from qnx.com |
| QEMU | 11.1.4 (the target's `virt-7.2` machine needs 7.2 or later) | `brew install qemu` |
| Colima and Docker | Colima 0.10.3 (VZ, with Rosetta), Docker 29.10.1 | `brew install colima docker` |
| The Linux VM | Colima's Ubuntu 24.04.4, kernel 6.8.0-117-generic, gcc 13.3.0, and that kernel's headers | comes with Colima; the build tools: see below |
| Python | 3.12 (CI) and 3.15 (the Mac); standard library only | `brew install python`, or the system's |

- **Target**: QEMU, `aarch64le`: the `virt-7.2` machine with a Cortex-A57, booting an image made by
  `mkqnximage --type=qemu --arch=aarch64le --secpol=open` (`env/build-image.sh`, `env/boot-qemu.sh`).
  `env/` comes from Parole, our earlier prototype in this hackathon (not in this repository), hence
  its hostname and paths.
- **Toolchain**: `qcc -Vgcc_ntoaarch64le` (gcc 12.2.0) from SDP 8.0, run in a `linux/amd64` Docker
  container (`env/Dockerfile`), so it works on an Apple Silicon Mac too. The bus driver links
  `libi2c-master` from the I2C DDK (package `com.qnx.qnx800.target.bsp.i2c`).
- **Linux side** (the judge's reference): Colima's VM, which the tools reach with `colima ssh`:
  Ubuntu 24.04, kernel `6.8.0-117-generic`, which carries Ubuntu's backports; the drivers
  themselves are built from the v6.8 sources in `ferry/third_party/linux`, against that kernel's
  headers. Only that kernel was tried.

```sh
git clone https://github.com/shaunmortal/ferry ~/ferry && cd ~/ferry   # under your home folder: Colima shares only that
colima start --vm-type vz --vz-rosetta --cpu 4 --memory 3   # Docker, and the Linux VM
colima ssh -- sh -c 'sudo apt-get update && sudo apt-get install -y build-essential linux-headers-$(uname -r)'
env/create-container.sh                             # the qnx-build container (Docker, linux/amd64)
cp ~/Downloads/qnx-setup-*-linux.run ~/qnx-qsc/installer/   # the QNX Software Center installer, from qnx.com
env/run.sh env/qsc-setup.sh                         # SDP 8.0 into ~/qnx800 (interactive: you accept QNX's licence)
env/run.sh env/build-image.sh                       # the aarch64le QEMU image
env/boot-qemu.sh                                    # boot it; env/qnx-ssh.sh reaches it on 127.0.0.1:2222
```

Then, from the repository root:

```sh
./ferry/deploy.sh                                   # build the QNX side, copy it to /tmp/ferry
colima ssh -- make -C "$PWD/ferry/linux"            # build ferry_i2c.ko and the reference modules
python3 ferry/tools/judge.py tmp006 -n 50           # judge one driver on 50 random states
python3 ferry/tools/judge.py -n 50                  # judge every driver (the stored results: seed 1, 50 states)
python3 ferry/tools/judge.py --write -n 10          # also write each writable file back (results/judge-write)
python3 ferry/tools/summary.py                      # the results table in EVIDENCE.md
python3 ferry/tools/bench.py self                   # Linux against Linux; also: absent, pace, soak,
python3 ferry/tools/bench.py mutants --every --write  # and planted bugs (see "Can the judge be trusted?")
python3 ferry/tools/test_judge.py                   # checks for the judge's own logic
python3 ferry/tools/kunit.py --mutants              # Linux's own unit tests on QNX, and against each planted bug
python3 ferry/tools/report.py                       # results/ferry-report.html: every state, Linux and QNX side by side
python3 ferry/tools/figures.py                      # this page's charts, from the stored results
python3 ferry/tools/crash_demo.py                   # fault isolation under SLM
python3 ferry/tools/sensors_demo.py                 # one application, the same printout on both systems
python3 ferry/tools/modtests.py                     # the hwmon maintainer's tests, on Linux and on QNX
python3 ferry/tools/ddk_demo.py                     # bmp280 on a second DDK bus, against its physical truth
python3 ferry/tools/prio_demo.py                    # the driver runs at its reader's priority (QNX only)
ferry/secpol/enforce.sh && python3 ferry/tools/secpol_demo.py   # secpol enforced: each driver only its own paths
python3 ferry/tools/bench.py secpol --every --write             # every driver judged again in its own restricted type
```

`ferry/third_party/linux` and `ferry/shim/` contain Linux kernel code and are GPL-2.0, as is the
rest of `ferry/`. See `ferry/third_party/linux/COPYING`. The exception is
`ferry/rpi4/i2c-bcm2711-qemu.patch`, a change to the I2C driver in QNX's Raspberry Pi 4 BSP: like
that source, it is Apache-2.0.
