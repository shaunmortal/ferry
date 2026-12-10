# Ferry

**Unmodified Linux sensor drivers on QNX 8.0, each in its own process, checked against Linux
byte for byte.**

Ferry takes I2C sensor drivers from Linux v6.8 (hwmon and IIO: temperature, humidity, light,
pressure, magnetometers, accelerometers, ADCs, DACs, potentiometers) and runs them on QNX 8.0
without changing a line:

- **One driver, one process.** Each driver is compiled against Ferry's shim into its own QNX
  program, `ferry-<driver>`. That program is a resource manager that serves the driver's sysfs
  files at the paths they have on Linux: `/sys/bus/iio/devices/iio:device0/in_temp_raw`,
  `/sys/class/hwmon/hwmon0/temp1_input`. A crash takes down one driver, not the system.
- **Same files, same bytes.** A judge loads the same random chip state into Linux and into
  QNX, then compares every file the driver serves and every byte the driver puts on the I2C
  bus. On Linux it runs the same driver source, built as a module.
- **Bugs fall out.** Random register contents drive the drivers down paths that real chips
  rarely take. Both sides run the reference kernel's UBSAN, so out-of-bounds reads are caught
  at the same source line on Linux and on QNX.

## For judges

**In one sentence:** Ferry runs Linux v6.8 I2C sensor drivers on QNX 8.0 without changing a line,
one restartable process each, and checks every file they serve and every byte they put on the bus
against the same drivers on Linux.

**See it without QNX (one file, works offline):** open `results/ferry-report.html` in a browser.

1. Pick any driver on the left: every random chip state, every file and every I2C transaction,
   Linux and QNX side by side.
2. **Findings**: four Linux v6.8 bugs (two still in torvalds/master), one QNX behaviour, and three
   bugs the judge found in Ferry itself.
3. **Can the judge be trusted?**: Linux against Linux, no chip, write-back, planted bugs, soak.
4. **Fault isolation: replay**: a v6.8 kernel bug kills one driver; QNX's SLM restarts it while
   the other two keep serving. Recorded on QNX.

**The evidence:**

| | |
|---|---|
| Drivers | 95 unmodified Linux v6.8 drivers (hwmon and IIO), each its own QNX resource manager |
| Judged states | 4750 random chip images: 4589 identical, 161 explained, 0 unexplained |
| Write-back | 4802 writes to sysfs files on both sides: 940 of 950 states the same or explained; 10 lm63 states differ, and Linux's lm63 differs from itself the same way |
| Planted bugs | 12 of 14 bugs planted in the shim caught; the unchanged shim on 94 drivers: no false alarm |
| Soak | 12,400 reads a side with 4 readers at once and 10 restarts a driver: no process died, no sanitizer report |

**Why it matters:** a QNX system that needs a sensor driver today gets one from the vendor or has
it written. Linux already has drivers for hundreds of I2C sensors, written against the datasheets
and reviewed upstream. Ferry runs that code as it is, in an isolated, restartable process that
drops its privileges after probe, and gives a way to check each driver before trusting it. The
same check finds bugs in Linux.

**Where it uses QNX:** resource managers serve every sysfs file; the bus is a standard I2C DDK
driver (`libi2c-master`); SLM supervises and restarts drivers; each driver runs in its own secpol
type; procmgr abilities are dropped once probe is done. Details in
[QNX pieces it uses](#qnx-pieces-it-uses).

**Limits, plainly:**

- No real hardware. The chips are simulated (one chip model, the same code on both sides) and the
  target is QEMU. Drivers use the standard QNX I2C devctls, so on a board only the bus process
  should change; that has not been tried on a board.
- Correctness only. Ferry publishes no timing or performance figures.
- "Explained" covers four classes, defined under [Results](#results). The widest, "repeats only",
  allows a different number of polls; Linux differs from itself in the same way
  ([Linux against Linux](#can-the-judge-be-trusted)).
- Two planted bugs escape the judge, for reasons given under the planted-bug table. Three fetched
  drivers are not judged (see [Notes](#notes)).
- secpol: `secpolgenerate` learned each driver's policy (`ferry/secpol/ferry-drivers.secpol`), but
  the target image still runs in learning mode, so that policy is not enforced yet.
- The tmp006/tmp007 fix is drafted but not yet sent upstream.
- Licence: the drivers are GPL-2.0, and so is each `ferry-<driver>` program, which links them with
  the shim. Other programs reach a driver only through its files and QNX messages, as with any
  other process.

## What the judge found

| Finding | Where | Status upstream |
|---|---|---|
| `sampling_frequency` indexes a 5-row table with a 3-bit chip field (CR = 5, 6, 7): an out-of-bounds read of kernel memory into sysfs. Linux UBSAN and QNX UBSAN both report it at the same line. | `drivers/iio/temperature/tmp006.c:114`, `tmp007.c:137` (v6.8 lines) | still in torvalds/master (checked 10 Dec 2026); fix drafted, not sent |
| Probe registers the IIO device before it loads its defaults. Registration makes the driver core resume the chip, so the chip is first powered with zeroed settings (ATIME `0xff`); this shows on the bus, on both sides. | `drivers/iio/light/tsl2583.c` (probe) | still in torvalds/master (checked 10 Dec 2026) |
| A negative temperature comes back as a read error (`read()` returns a value above `MAX_ERRNO`). | `drivers/iio/pressure/dps310.c` | fixed upstream in 9dd6b32e76ff, after v6.8 |
| The IIO core calls a missing `read_event_config` callback through a NULL pointer (tsl2561 without an IRQ). On Linux this is a kernel oops. Under Ferry it kills one process, which QNX's SLM restarts. | `drivers/iio/industrialio-event.c` | fixed upstream in c4ec8dedca96, after v6.8 |
| Ferry's own `clamp()` took `min(max(v, lo), hi)`. With `lo > hi` (stts751 clamps a new minimum to its cached maximum) the kernel's `__clamp()` gives `lo` and Ferry gave `hi`, so a different byte went to the chip. Found by the write-back judge. | `ferry/shim/include/ferry/kernel.h` | Ferry bug, fixed: the shim now has the kernel's macro |
| Ferry's IIO core did not resume the parent device when it registered an IIO device, as Linux's driver core does: tsl2580's first bus transactions differed. Found by the judge. | `ferry/shim/src/iio.c` | Ferry bug, fixed; the planted-bug benchmark puts it back, and the judge catches it |
| Ferry's driver process wrote its probe status file in place, and `ferry-cat`, which waits for that file, could read it before it was whole: once in 950 write-back states (tmp108) the judge saw an empty probe result on QNX. | `ferry/shim/src/main.c` | Ferry bug, fixed: the file is written under another name, then renamed |
| QNX 8.0's I2C master framework answers a zero-length `DCMD_I2C_SEND` with `EOK` but never passes it to the bus driver. On hardware, hih6130's measurement request (a zero-length write) would be lost. | QNX I2C framework (`ferry-i2ctest` shows it) | QNX behaviour, documented here |

## Results

`ferry/tools/summary.py` prints the full table from `results/judge/`, and `ferry/tools/report.py` turns the
same results into one web page that shows, for any state, every file and every bus transaction,
Linux and QNX side by side. Each row is one driver; each
state is one random chip image, the same on both sides.

- **identical**: every file and every bus message the same.
- **repeats only**: files the same, and the bus logs differ only in how often a reading was
  polled or re-read. On a register-file chip a repeated read changes nothing; how often a
  driver re-reads before its cache or timeout expires depends on its clock. Linux does not
  agree with itself on this from run to run either.
- **after UB both caught**: both sides' UBSAN reported the same check at the same line of the
  driver, and the values read past it differ, as they may.
- **zero-length writes**: everything else the same; see the QNX finding above.

Seed 1, 50 states a driver:

| driver | states | bound | identical | repeats only | after UB both caught | zero-length writes | differ | notes |
|---|---|---|---|---|---|---|---|---|
| dps310 | 50 | 23 | 28 | 22 | 0 | 0 | 0 | iio/in_temp_input: value returned as an error |
| hih6130 | 50 | 50 | 0 | 0 | 0 | 50 | 0 |  |
| lm63 | 50 | 50 | 1 | 49 | 0 | 0 | 0 |  |
| sht3x | 50 | 50 | 42 | 8 | 0 | 0 | 0 |  |
| tmp006 | 50 | 50 | 34 | 0 | 16 | 0 | 0 | index out of bounds at tmp006.c:114; index out of bounds at tmp006.c:115 |
| tmp007 | 50 | 50 | 34 | 0 | 16 | 0 | 0 | index out of bounds at tmp007.c:137; index out of bounds at tmp007.c:138 |
| 89 other drivers | 4450 | | 4450 | 0 | 0 | 0 | 0 | every state identical |
| **95 drivers** | 4750 | | 4589 | 79 | 32 | 50 | 0 | |

## Can the judge be trusted?

`ferry/tools/bench.py` puts the judge itself to the test (results in `results/ferry-bench/`, and on the
report's "Can the judge be trusted?" page). Correctness only: nothing is timed.

| Check | What it does | Result |
|---|---|---|
| **Linux against Linux** | every judged state run on Linux a second time | 4705 of 4750 states identical; 45 differ in repeats only (dps310 23, sht3x 22); none otherwise. Read with a 2 ms pause before each file, Linux differs from its own run in 49 of 50 lm63 states, in repeats only: the class the judge gives lm63 against QNX. |
| **No chip** | each driver with nothing at its address, on both sides | 95 of 95 drivers the same on both sides (one in repeats only). 71 fail probe on both; 24 bind on both and serve errors, errno for errno. |
| **Write-back** | each writable file written with what it reads, then everything read again | 950 states, 4802 writes (3208 accepted, 1594 refused with an errno; each the same on both sides). 922 states identical, 18 explained (10 zero-length writes, 4 repeats only, 4 after UB both caught), 10 differ: all lm63's, whose writes depend on when its cache runs out. Linux shows it on its own: with a 2 ms pause before each file, Linux's lm63 differs from its own run in 10 of 10 states. This check found a Ferry bug (`clamp()`, see above), since fixed. |
| **Planted bugs** | one bug at a time planted in the shim, run on QNX against the judge's Linux results | 12 of 14 caught (table below). The unchanged shim, run the same way on all 94 drivers whose judge run is clean: no difference in any state. |
| **Soak** | 6 drivers on one bus, 4 readers at once, 25 passes each, then 10 restarts of each driver; on QNX and on Linux | 12,400 reads on each side. The only values that changed: five `in*_alarm` files of adc128d818, on both sides (the driver clears an alarm once it has reported it). Every read after a restart as before it, no process died, no sanitizer report. |

Planted bugs, each run on QNX with the write-back pass against every driver whose source uses the code it breaks (10 states a driver), and compared with the judge's Linux results:

| Bug | What it breaks | Verdict | First difference |
|---|---|---|---|
| `regmap-endian` | regmap reads 16-bit values in the wrong byte order | caught by 9 of 10 | ads7828: `after/hwmon/in0_input: linux '820\\n' qnx '10153\\n'` |
| `regmap-update-always-writes` | regmap_update_bits writes even when the value does not change | caught by 9 of 15 | STK3310: `bus: linux ['w 48 3e', 'r 48 13', 'w 48 00', 'r 48 ba', 'w 48 00 bb', 'w 48 04', 'r 48 51'...` |
| `regmap-volatile-cached` | regmap serves volatile registers from its cache | caught by 1 of 15 | mmc35240: `after/iio/in_magn_x_raw: linux '-13618\\n' qnx '!EIO'` |
| `smbus-word-byte-order` | SMBus read word returns its bytes swapped | caught by 33 of 37 | ad7291: `after/iio/events/in_temp0_thresh_either_hysteresis: linux '548\\n' qnx '516\\n'` |
| `smbus-block-short` | SMBus I2C block read copies one byte too few | caught by 7 of 9 | dmard09: `after/iio/in_accel_z_raw: linux '-29\\n' qnx '3\\n'` |
| `iio-negative-micro` | IIO prints negative INT_PLUS_MICRO values without their sign handling | caught by 1 of 33 | t5403: `after/iio/in_pressure_input: linux '-18.537000\\n' qnx '-18.4294430296\\n'` |
| `iio-fraction-negative-zero` | IIO prints a FRACTIONAL value between -1 and 0 without its minus sign | **not caught** (11 drivers) |  |
| `sign-extend-off-by-one` | sign_extend32 takes the sign from the wrong bit | caught by 18 of 19 | ad7291: `after/iio/events/in_temp0_thresh_falling_value: linux '-368\\n' qnx '3728\\n'` |
| `div-round-closest-truncates` | DIV_ROUND_CLOSEST truncates instead of rounding | caught by 11 of 18 | adc128d818: `after/hwmon/in0_min: linux '2401\\n' qnx '2400\\n'` |
| `hwmon-ignores-is-visible` | hwmon shows attributes the driver's is_visible hides | caught by 3 of 17 | lm75: `after/hwmon/temp1_alarm: linux '(absent)' qnx '!EINVAL'` |
| `pm-no-parent-resume` | registering an IIO device does not resume its parent (a bug Ferry had) | caught by 1 of 5 | tsl2580: `bus: linux ['w 39 92', 'r 39 9a', 'w 39 80 01', 'w 39 82 00', 'w 39 81 ff', 'w 39 87 00', ...` |
| `pm-autosuspend-at-once` | runtime PM suspends at once, ignoring the autosuspend delay | caught by 3 of 5 | bh1780: `bus: linux ['w 29 80 03', 'w 29 8a', 'r 29 f2', 'w 29 80 00', 'w 29 80 03', 'w 29 8c', 'r ...` |
| `msleep-returns-at-once` | msleep does not sleep | **not caught** (25 drivers) |  |
| `kstrto-rejects-newline` | kstrto* refuses the newline echo leaves on a value | caught by 16 of 17 | adc128d818: `write/hwmon/in0_max: linux 'ok' qnx '!EINVAL'` |

Not caught: a FRACTIONAL value between -1 and 0 is printed by none of the 95 drivers in any of the judge's 4750 Linux states, so no state reaches that code; and a `msleep()` that does not sleep changes only how often a driver polls, which the judge counts as timing on purpose (Ferry makes no timing claims).

## How it works

```
            same driver source (third_party/linux, v6.8, unmodified)
                 |                                   |
       Linux module (.ko)                   ferry-<driver> on QNX 8.0
       Linux i2c + IIO/hwmon core           Ferry shim: i2c, regmap, IIO, hwmon, runtime PM,
                 |                          devres, workqueues; sysfs as a resource manager
                 |                                   |
       ferry_i2c.ko (I2C adapter)           i2c-ferry (QNX I2C DDK bus driver)
                 \                                   /
                  `---- chip/fchip.c: one chip model, the same code on both sides ----'
```

- `ferry/chip/fchip.c`: the simulated chip, 8-bit or 16-bit registers, shared by both buses.
- `ferry/linux/ferry_i2c.c`: the Linux adapter. It logs every message to debugfs.
- `ferry/qnx/i2c-ferry.c`: the QNX bus, built on the QNX I2C DDK (`libi2c-master`). It logs every
  message to `/dev/ferry/log`.
- `ferry/shim/`: what a driver calls, ported from Linux v6.8 with the same rules. Some parts are
  copied verbatim, marked as such: the IIO event attributes, `iio_enum_*`,
  `read_poll_timeout()`, the cmdline and `simple_strto*` helpers. Others follow the v6.8 code
  rule for rule, such as runtime PM (`runtime.c`) and what the driver core does around probe
  (`dd.c`). It is built
  with the reference kernel's code-generation flags (`-fno-strict-overflow`,
  `-fno-strict-aliasing`, `-fno-delete-null-pointer-checks`, zeroed stack variables) and its
  UBSAN checks, so undefined behaviour means the same thing on both sides.
- `ferry/tools/judge.py`: the judge. For each state it binds the driver with `new_device` on Linux
  and starts `ferry-<driver>` on QNX, reads every file with `ferry/tools/ferry-cat.c` (the same
  program on both sides), and compares the files, the bus logs, the sanitizer reports and how
  each driver process ended.

## QNX pieces it uses

- **Resource managers**: every sysfs file of every driver is served by that driver's process.
- **I2C DDK**: the bus is a standard QNX I2C master driver, so drivers use the standard
  `DCMD_I2C_*` devctls. On a board only the bus process would change.
- **SLM** (System Launch and Monitor): `ferry/tools/crash_demo.py` runs three drivers as SLM
  components with `<SLM:repair>restart</SLM:repair>`. When the v6.8 IIO bug kills tsl2561,
  SLM logs the signal and restarts it while the other two drivers keep serving.
- **secpol**: each driver runs in its own type (`<SLM:type>ferry_<driver>_t`).
  `secpolgenerate` learned what each one needs (`ferry/secpol/ferry-drivers.secpol`): attach its own
  sysfs paths and connect to the bus process. A second IIO driver also connects to the process
  that serves `iio:device0`, to find a free device number.
- **procmgr abilities**: once probe is done, a driver process drops every ability it holds.

## Run it

You need the QNX SDP 8.0 build container (`env/`), a QNX 8.0 aarch64 target reachable over ssh,
and a Linux VM with headers for its kernel (Colima, Ubuntu 6.8 here).

```sh
env/create-container.sh                             # the qnx-build container (Docker, linux/amd64)
env/run.sh env/qsc-setup.sh                         # SDP 8.0 into ~/qnx800 (interactive: you accept QNX's licence)
env/run.sh env/build-image.sh                       # the aarch64le QEMU image
env/boot-qemu.sh                                    # boot it; env/qnx-ssh.sh reaches it on 127.0.0.1:2222
```

Then, from the repository root:

```sh
./ferry/deploy.sh                                   # build the QNX side, copy it to /tmp/ferry
colima ssh -- make -C "$PWD/ferry/linux"            # build ferry_i2c.ko and the reference modules
python3 ferry/tools/judge.py tmp006 -n 50           # judge one driver on 50 random states
python3 ferry/tools/judge.py -n 10                  # judge every driver
python3 ferry/tools/judge.py --write -n 10          # also write each writable file back (results/judge-write)
python3 ferry/tools/summary.py                      # the table above
python3 ferry/tools/bench.py self                   # Linux against Linux; also: absent, pace, soak,
python3 ferry/tools/bench.py mutants --every --write  # and planted bugs (see "Can the judge be trusted?")
python3 ferry/tools/test_judge.py                   # checks for the judge's own logic
python3 ferry/tools/report.py                       # results/ferry-report.html: every state, Linux and QNX side by side
python3 ferry/tools/crash_demo.py                   # fault isolation under SLM
```

Add a driver: put its v6.8 source under `ferry/third_party/linux/drivers/<subsystem>/` and add a line
to `DRIVERS` in `ferry/tools/judge.py` (its I2C id, address, register layout, and any chip-ID bits
its probe checks).

## Notes

- The comparison with Linux is about correctness only: the same files, the same bytes. Ferry
  publishes no timing or performance figures.
- Three of the 98 drivers fetched are not judged: stk8312 (its probe waits for a bit no stored
  register sets), si1133 (needs an interrupt) and tsl2591 (no I2C id table).
- `ferry/third_party/linux` and `ferry/shim/` contain Linux kernel code and are GPL-2.0, as is the rest of
  `ferry/`. See `ferry/third_party/linux/COPYING`.
