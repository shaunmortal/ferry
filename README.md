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

![How Ferry works: the same Linux v6.8 driver source runs as a kernel module on Linux and as its own resource-manager process on QNX 8.0; both buses share one chip model, and a judge compares every sysfs file, every I2C byte and every UBSAN report.](ferry/docs/how-it-works.svg)

**See it without QNX (one file, works offline):** open `results/ferry-report.html` in a browser.

![Ferry's report: tmp006 on Linux and on QNX, state by state. Both UBSANs flag the same line; Linux's sysfs shows the memory read past the table, QNX shows 0.](ferry/docs/report.png)

1. Pick any driver on the left: every random chip state, every file and every I2C transaction,
   Linux and QNX side by side.
2. **Findings**: Linux v6.8 bugs in eleven drivers and the IIO core (nine of the drivers still
   in torvalds/master), one QNX behaviour, and the bugs found in Ferry itself.
3. **Can the judge be trusted?** (`ferry-report.html#bench`): Linux against Linux, no chip,
   write-back, planted bugs, soak, and one application printing the same readings on both systems.
4. **Fault isolation: replay** (`ferry-report.html#demo`): a v6.8 kernel bug kills one driver;
   QNX's SLM restarts it while the other two keep serving. Recorded on QNX.
5. **QNX underneath** (README): [secpol, enforced](#secpol-enforced), a driver in another driver's
   type is refused its paths; [priorities](#priorities-kept-through-the-driver), the driver runs at
   the priority of the reader it serves.

**The evidence:**

| | |
|---|---|
| Drivers | 233 unmodified Linux v6.8 drivers (hwmon and IIO), each its own QNX resource manager |
| Judged states | 11,650 random chip images: 11,291 identical, 359 explained, 0 unexplained |
| Comparisons | 556,422 sysfs results and 1,859,585 I2C transactions compared, Linux against QNX, one by one (the judge and its write-back pass; `summary.py --checks`) |
| Linux bugs | out-of-bounds reads, undefined shifts and an unbalanced regulator disable in eleven drivers still in torvalds/master; fixes for eight sent to their maintainers on 11 Dec 2026, checkpatch-clean, each checked on Linux with and without it ([What the judge found](#what-the-judge-found)) |
| Write-back | 22,098 writes to sysfs files on both sides: 2320 of 2330 states the same or explained; 10 lm63 states differ, and Linux's lm63 differs from itself the same way |
| Planted bugs | 12 of 14 bugs planted in the shim caught; the unchanged shim, run the same way on all 232 drivers whose judge run is clean: the same or explained in every state |
| Reach | 256 of the 371 single-file I2C drivers in Linux v6.8's IIO and hwmon build and link against the shim unchanged; 232 of them are judged, and so is bmp280, which has three files |
| Second bus | Linux's bmp280 on another I2C DDK bus driver, written for a different project, reads its simulated chip's physical truth to within 0.2 Pa ([Another bus](#another-bus-the-same-driver)) |
| Maintainer's tests | the Linux hwmon maintainer's own driver tests, read as data: 93 chips from 49 scripts. QNX serves the files Linux serves in all 93; of the scripts' 2,691 checks, Linux v6.8 passes 2,529 and QNX the same 2,529, and each check that fails, fails on both ([The maintainer's tests](#the-hwmon-maintainers-tests)) |
| Linux's unit tests | three of Linux v6.8's own tests for code the shim carries, unmodified, on QNX: IIO value formatting (KUnit, 6 of 6 cases), GENMASK (KUnit, 3 of 3) and kstrto* (477 strings, no warning). They found a rounding bug in Ferry that no judged state reached, now fixed, and catch 3 of the 14 planted bugs, among them one the judge cannot |
| Applications | `ferry-sensors`, one C source built for each system, prints the same readings on Linux and on QNX |
| Soak | 12,400 reads a side with 4 readers at once and 10 restarts a driver: no process died, no sanitizer report |

**Why it matters:** cars, factory machines, robots and medical devices carry many small I2C
sensors: temperature, humidity, light, pressure, motion. Each sensor on a QNX product needs a QNX
driver, so teams port or rewrite drivers that already exist, reviewed, in Linux: v6.8 has 376 I2C
drivers in IIO and hwmon alone. Ferry runs the Linux driver as it is, and gives evidence, state by
state, that it does on QNX what it does on Linux. 256 of those drivers already build against
Ferry's shim without a change ([How far it reaches](#how-far-it-reaches)).

**Why QNX is the right place for them:** on Linux a driver runs inside the kernel, so the v6.8
IIO bug Ferry replays (a NULL callback in tsl2561) is a kernel oops. On QNX the same code is one
user process among many: it can crash without touching the rest of the system, SLM restarts it,
its secpol type limits what it may reach, and it gives up its abilities after probe. A real-time
control loop on the same system does not share an address space with any sensor driver.

**Where it uses QNX:** resource managers serve every sysfs file; the bus is a standard I2C DDK
driver (`libi2c-master`); SLM supervises and restarts drivers; each driver runs in its own secpol
type; procmgr abilities are dropped once probe is done. Details in
[QNX pieces it uses](#qnx-pieces-it-uses).

**Limits, plainly:**

- No real hardware. The chips are simulated (one chip model, the same code on both sides) and the
  target is QEMU. Drivers use the standard QNX I2C devctls, so on a board only the bus process
  should change. A second, separately written DDK bus driver carries bmp280 unchanged, but no
  board has been tried.
- Correctness only. Ferry publishes no timing or performance figures.
- "Explained" covers four classes, defined under [Results](#results). The widest, "repeats only",
  allows a different number of polls; Linux differs from itself in the same way
  ([Linux against Linux](#can-the-judge-be-trusted)).
- Two planted bugs escape the judge, for reasons given under the planted-bug table. 24 drivers that
  build are not judged (see [Notes](#notes)).
- secpol: the rules of the crash demo's three drivers were learned by `secpolgenerate`; those of
  the other 230 are generated from the file names the judge saw each driver serve. A type may
  attach those names in any IIO or hwmon device directory (secpol's `*`), so it could shadow the
  same-named file of another driver. Two drivers that probe at the same instant can take the same
  device number; SLM starts them one after another (`<SLM:depend>`).
- Fixes for eight of the Linux bugs (tmp006, tmp007, adm1029, ads1100, tsl2583, lm93, hmc5843,
  adxl313) were sent to their maintainers on 11 Dec 2026 (threads linked in
  [What the judge found](#what-the-judge-found); the patches are in `ferry/upstream/`). They were
  checked on Linux against a simulated chip, not on hardware.
- Licence: the drivers are GPL-2.0, and so is each `ferry-<driver>` program, which links them with
  the shim. Other programs reach a driver only through its files and QNX messages, as with any
  other process.

## What the judge found

| Finding | Where | Status upstream |
|---|---|---|
| `sampling_frequency` indexes a 5-row table with a 3-bit chip field (CR = 5, 6, 7): an out-of-bounds read of kernel memory into sysfs. Linux UBSAN and QNX UBSAN both report it at the same line. | `drivers/iio/temperature/tmp006.c:114`, `tmp007.c:137` (v6.8 lines) | still in torvalds/master (checked 10 Dec 2026); fixes sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202328.70660-1-ayushkumar2.0ds@gmail.com/)) |
| Probe registers the IIO device before it loads its defaults. Registration makes the driver core resume the chip, so the chip is first powered with zeroed settings (ATIME `0xff`); this shows on the bus, on both sides. | `drivers/iio/light/tsl2583.c` (probe) | still in torvalds/master (checked 10 Dec 2026); fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202731.72090-1-ayushkumar2.0ds@gmail.com/)) |
| `fan1_min` and `fan2_min` share `fan1_input`'s `show()` with index 2 and 3, and that `show()` also indexes `fan_div[]`, a 2-entry array and the struct's last member: every read of either file, on any chip, reads past the end of the driver's data. Both UBSANs report it at the same line. | `drivers/hwmon/adm1029.c:175` | still in torvalds/master (checked 10 Dec 2026), present since the driver's first commit in 2007; fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202751.72157-1-ayushkumar2.0ds@gmail.com/)) |
| Runtime suspend disables the `vdd` regulator, and the devm action registered at probe disables it again when the device is unbound after 2 s idle: Linux warns "unbalanced disables". Seen on Linux only, because the shim's regulators keep no count. | `drivers/iio/adc/ti-ads1100.c` (runtime suspend, probe) | still in torvalds/master (checked 10 Dec 2026); fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202724.72070-1-ayushkumar2.0ds@gmail.com/)) |
| A shift by a value read from the chip, unchecked: isl29501 shifts by `REG_PHASE_EXP`, w83773g shifts 16000 by its conversion-rate register, lm25066 shifts 1 by its `SAMPLES_FOR_AVG` register. 32 or more is undefined (the judge's random states gave values such as 161 and 189). Only a chip that returns such a value triggers it. Both UBSANs agree. | `drivers/iio/proximity/isl29501.c:289`, `drivers/hwmon/w83773g.c:151`, `drivers/hwmon/pmbus/lm25066.c:314` | still in torvalds/master (checked 10 Dec 2026) |
| `prochot1_interval` and `prochot2_interval` index a 10-entry table with a 4-bit register field: a chip value of 10 to 15 reads kernel memory into sysfs (Linux printed `1685091679`). Both UBSANs report it at the same line. | `drivers/hwmon/lm93.c:706` | still in torvalds/master (checked 10 Dec 2026); fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202757.72180-1-ayushkumar2.0ds@gmail.com/)) |
| `temp3_auto_pwm_min` reads `block9[2]` of a 2-row array of PWM control registers (it gets the cached `TEMP_BASE(3)` that follows), and its store reads register `0xd3`, also `TEMP_BASE(3)`, as PWM control 4. Both UBSANs report the read. | `drivers/hwmon/lm93.c:1529`, `:1551` | still in torvalds/master (checked 10 Dec 2026) |
| `sampling_frequency` takes all of `CONFIG_REG_A`, shifted right by 2, as its index, the rate bits unmasked: with any of bits 7 to 5 set (the averaging bits of HMC5883L and HMC5983, HMC5983's temperature-compensation bit) it indexes past the 7-row table, through a pointer that UBSAN cannot bound, and Linux and QNX print different memory. Each of hmc5843's 41 differing states has such a value, and none of its 9 identical ones; Linux, run twice, differs from itself in 8. | `drivers/iio/magnetometer/hmc5843_core.c:387` | still in torvalds/master (checked 11 Dec 2026), since f326a5250611 (2014); fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202737.72111-1-ayushkumar2.0ds@gmail.com/)) |
| `sampling_frequency` subtracts 6 from the 4-bit rate field of `BW_RATE` and indexes a 10-row table with it: a rate code of 0 to 5 reads before the table. Only a chip that returns such a code triggers it. Both UBSANs report it at the same line. | `drivers/iio/accel/adxl313_core.c:291` | still in torvalds/master (checked 11 Dec 2026); fix sent 11 Dec 2026 ([thread](https://lore.kernel.org/all/20261211202743.72134-1-ayushkumar2.0ds@gmail.com/)) |
| A negative temperature comes back as a read error (`read()` returns a value above `MAX_ERRNO`). | `drivers/iio/pressure/dps310.c` | fixed upstream in 9dd6b32e76ff, after v6.8 |
| `vrm_show()` and `vrm_store()` take the hwmon device's drvdata, which is the I2C client, as `struct lm87_data`: `vrm` prints a byte of `struct i2c_client` (255 on Linux, 0 under Ferry), and a write to it writes into the client. The judge saw it because the two kernels' clients differ. | `drivers/hwmon/lm87.c:603` | fixed upstream in 5b51ff0887b9, after v6.8 |
| The IIO core calls a missing `read_event_config` callback through a NULL pointer (tsl2561 without an IRQ). On Linux this is a kernel oops. Under Ferry it kills one process, which QNX's SLM restarts. | `drivers/iio/industrialio-event.c` | fixed upstream in c4ec8dedca96, after v6.8 |
| Ferry's own `clamp()` took `min(max(v, lo), hi)`. With `lo > hi` (stts751 clamps a new minimum to its cached maximum) the kernel's `__clamp()` gives `lo` and Ferry gave `hi`, so a different byte went to the chip. Found by the write-back judge. | `ferry/shim/include/ferry/kernel.h` | Ferry bug, fixed: the shim now has the kernel's macro |
| Ferry's IIO core did not resume the parent device when it registered an IIO device, as Linux's driver core does: tsl2580's first bus transactions differed. Found by the judge. | `ferry/shim/src/iio.c` | Ferry bug, fixed; the planted-bug benchmark puts it back, and the judge catches it |
| Ferry's IIO core shifted a negative `IIO_VAL_FRACTIONAL_LOG2` value with `>>`, towards minus infinity; Linux's `shift_right()` (`timex.h`) shifts its magnitude, towards zero: -123/2^10 printed `-0.120117188`, Linux `-0.120117187`. No judged state reached it; Linux's own unit test for the IIO core did ([Can the judge be trusted?](#can-the-judge-be-trusted)). | `ferry/shim/src/iio.c` | Ferry bug, fixed |
| Ferry's driver process wrote its probe status file in place, and `ferry-cat`, which waits for that file, could read it before it was whole: once in 950 write-back states (tmp108) the judge saw an empty probe result on QNX. | `ferry/shim/src/main.c` | Ferry bug, fixed: the file is written under another name, then renamed |
| Ferry's regmap had no `regcache_hw_init()` and an empty `regcache_sync()`: isl29018, isl29028 and isl76682 read their registers back at init on Linux and not on QNX, and max6621's probe-time sync wrote three registers on Linux only. Found by the judge. | `ferry/shim/src/regmap.c` | Ferry bug, fixed: both now follow v6.8's `regcache.c` |
| Ferry matched a client by the driver's id table only. Linux also matches a `new_device` client by its OF `compatible`, after the vendor's comma, so vcnl3020, which has no id table, bound on Linux and not on QNX. | `ferry/shim/src/main.c`, `i2c.c` | Ferry bug, fixed: `i2c_of_match_device()` as in v6.8 |
| The judge unloaded the driver under test whenever its file name had a `-`: `modprobe -R` names the module `ti_adc081c`, the judge compared `ti-adc081c`. Seven drivers looked as if they failed probe on Linux. | `ferry/tools/judge.py` | Judge bug, fixed (`unload_others()`) |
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
  driver (for a split driver, of its core), and the values read past it differ, as they may. Two
  more cases go here, each named in the driver's judge entry (`linux_bug`), where a Linux bug reads
  memory that is not the driver's in a way UBSAN cannot see: lm87's `vrm` reads the I2C client as
  the driver's data (a v6.8 bug fixed upstream in 5b51ff0887b9), and hmc5843's
  `sampling_frequency` indexes its table through a pointer (still upstream, see above). That file
  alone may differ, and the bus must agree.
- **zero-length writes**: everything else the same; see the QNX finding above.

Seed 1, 50 states a driver:

| driver | states | bound | identical | repeats only | after UB both caught | zero-length writes | differ | notes |
|---|---|---|---|---|---|---|---|---|
| adm1029 | 50 | 50 | 50 | 0 | 0 | 0 | 0 | index out of bounds at adm1029.c:175 |
| adxl313 | 50 | 50 | 29 | 0 | 21 | 0 | 0 | index out of bounds at adxl313_core.c:291; index out of bounds at adxl313_core.c:292 |
| dps310 | 50 | 23 | 28 | 22 | 0 | 0 | 0 | iio/in_temp_input: value returned as an error |
| hih6130 | 50 | 50 | 0 | 0 | 0 | 50 | 0 |  |
| hmc5843 | 50 | 50 | 9 | 0 | 41 | 0 | 0 | iio/in_magn_sampling_frequency: Linux bug still in torvalds/master (read_raw() indexes the 7-row regval_to_samp_freq with all of CONFIG_REG_A >> 2, its rate bits unmasked) |
| hs3001 | 50 | 50 | 0 | 0 | 0 | 50 | 0 |  |
| isl29501 | 50 | 50 | 50 | 0 | 0 | 0 | 0 | shift out of bounds at isl29501.c:289 |
| lm25066 | 50 | 50 | 50 | 0 | 0 | 0 | 0 | shift out of bounds at lm25066.c:314 |
| lm63 | 50 | 50 | 1 | 49 | 0 | 0 | 0 |  |
| lm87 | 50 | 50 | 30 | 0 | 20 | 0 | 0 | hwmon/vrm: Linux bug fixed by 5b51ff0887b9 (vrm_show() reads struct i2c_client as struct lm87_data) |
| lm93 | 50 | 50 | 17 | 0 | 33 | 0 | 0 | index out of bounds at lm93.c:1529; index out of bounds at lm93.c:706 |
| lm95234 | 50 | 50 | 49 | 1 | 0 | 0 | 0 |  |
| sht3x | 50 | 50 | 48 | 2 | 0 | 0 | 0 |  |
| tmp006 | 50 | 50 | 34 | 0 | 16 | 0 | 0 | index out of bounds at tmp006.c:114; index out of bounds at tmp006.c:115 |
| tmp007 | 50 | 50 | 34 | 0 | 16 | 0 | 0 | index out of bounds at tmp007.c:137; index out of bounds at tmp007.c:138 |
| tsl2591 | 50 | 50 | 20 | 30 | 0 | 0 | 0 |  |
| vcnl3020 | 50 | 50 | 42 | 8 | 0 | 0 | 0 |  |
| w83773g | 50 | 50 | 50 | 0 | 0 | 0 | 0 | shift out of bounds at w83773g.c:151 |
| 215 other drivers | 10750 | | 10750 | 0 | 0 | 0 | 0 | every state identical |
| **233 drivers** | 11650 | | 11291 | 112 | 147 | 100 | 0 | |

## Can the judge be trusted?

`ferry/tools/bench.py` puts the judge itself to the test (results in `results/ferry-bench/`, and on the
report's "Can the judge be trusted?" page). Correctness only: nothing is timed.

| Check | What it does | Result |
|---|---|---|
| **Linux against Linux** | every judged state run on Linux a second time | 11,566 of 11,650 states identical; 76 differ in repeats only (dps310 23, sht3x 22, vcnl3020 18, tsl2591 13), and 8 are hmc5843's, whose out-of-bounds read (see above) gets different memory from run to run; none otherwise. Read with a 2 ms pause before each file, Linux differs from its own run in 49 of 50 lm63 states, in repeats only: the class the judge gives lm63 against QNX. |
| **No chip** | each driver with nothing at its address, on both sides | 233 of 233 drivers the same on both sides (one, lm63, in repeats only). 160 fail probe on both; 73 bind on both and serve errors, errno for errno. |
| **Write-back** | each writable file written with what it reads, then everything read again | 2330 states, 22,098 writes (18,254 accepted, 3844 refused with an errno; each the same on both sides). 2260 states identical, 60 explained (20 zero-length writes, 12 repeats only, 28 after UB both caught), 10 differ: all lm63's, whose writes depend on when its cache runs out. Linux shows it on its own: with a 2 ms pause before each file, Linux's lm63 differs from its own run in 10 of 10 states. This check found a Ferry bug (`clamp()`, see above), since fixed. |
| **Planted bugs** | one bug at a time planted in the shim, run on QNX against the judge's Linux results | 12 of 14 caught (table below). The unchanged shim, run the same way on all 232 drivers whose judge run is clean (every one but lm63; 2320 states): the same or explained in every state. An earlier run of this check had one ak8975 state differ: QNX's run let more than the driver's 50 ms autosuspend delay pass between two reads, so runtime PM powered the chip down in between (two more `w 0c 0a 00` on the bus). Linux's own ak8975, read with a 60 ms pause before each file, differs from its own run in 6 of 10 states the same way. |
| **Soak** | 6 drivers on one bus, 4 readers at once, 25 passes each, then 10 restarts of each driver; on QNX and on Linux | 12,400 reads on each side. The only values that changed: five `in*_alarm` files of adc128d818, on both sides (the driver clears an alarm once it has reported it). Every read after a restart as before it, no process died, no sanitizer report. |

Planted bugs, each run on QNX with the write-back pass against every judged driver whose source uses the code it breaks (10 states a driver), and compared with the judge's Linux results:

| Bug | What it breaks | Verdict | First difference |
|---|---|---|---|
| `regmap-endian` | regmap reads 16-bit values in the wrong byte order | caught by 11 of 12 | ads7828: `after/hwmon/in0_input: linux '820\\n' qnx '10153\\n'` |
| `regmap-update-always-writes` | regmap_update_bits writes even when the value does not change | caught by 17 of 27 | STK3310: `bus: linux ['w 48 3e', 'r 48 13', 'w 48 00', 'r 48 ba', 'w 48 00 bb', 'w 48 04', 'r 48 51', 'w 48 08...` |
| `regmap-volatile-cached` | regmap serves volatile registers from its cache | caught by 2 of 25 | mmc35240: `after/iio/in_magn_x_raw: linux '-13618\\n' qnx '!EIO'` |
| `smbus-word-byte-order` | SMBus read word returns its bytes swapped | caught by 59 of 68 | ad7291: `after/iio/events/in_temp0_thresh_either_hysteresis: linux '548\\n' qnx '516\\n'` |
| `smbus-block-short` | SMBus I2C block read copies one byte too few | caught by 11 of 15 | dmard09: `after/iio/in_accel_z_raw: linux '-29\\n' qnx '3\\n'` |
| `iio-negative-micro` | IIO prints negative INT_PLUS_MICRO values without their sign handling | caught by 1 of 59 | t5403: `after/iio/in_pressure_input: linux '-18.537000\\n' qnx '-18.4294430296\\n'` |
| `iio-fraction-negative-zero` | IIO prints a FRACTIONAL value between -1 and 0 without its minus sign | **not caught** (20 drivers) |  |
| `sign-extend-off-by-one` | sign_extend32 takes the sign from the wrong bit | caught by 24 of 27 | ad7291: `after/iio/events/in_temp0_thresh_falling_value: linux '-368\\n' qnx '3728\\n'` |
| `div-round-closest-truncates` | DIV_ROUND_CLOSEST truncates instead of rounding | caught by 26 of 43 | adc128d818: `after/hwmon/in0_min: linux '2401\\n' qnx '2400\\n'` |
| `hwmon-ignores-is-visible` | hwmon shows attributes the driver's is_visible hides | caught by 7 of 33 | lm75: `after/hwmon/temp1_alarm: linux '(absent)' qnx '!EINVAL'` |
| `pm-no-parent-resume` | registering an IIO device does not resume its parent (a bug Ferry had) | caught by 3 of 14 | tsl2580: `bus: linux ['w 39 92', 'r 39 9a', 'w 39 80 01', 'w 39 82 00', 'w 39 81 ff', 'w 39 87 00', 'w 39 80 0...` |
| `pm-autosuspend-at-once` | runtime PM suspends at once, ignoring the autosuspend delay | caught by 11 of 14 | bh1780: `bus: linux ['w 29 80 03', 'w 29 8a', 'r 29 f2', 'w 29 80 00', 'w 29 80 03', 'w 29 8c', 'r 29 d2 89',...` |
| `msleep-returns-at-once` | msleep does not sleep | **not caught** (45 drivers) |  |
| `kstrto-rejects-newline` | kstrto* refuses the newline echo leaves on a value | caught by 55 of 61 | adc128d818: `write/hwmon/in0_max: linux 'ok' qnx '!EINVAL'` |

Not caught: a FRACTIONAL value between -1 and 0 is printed by none of the 233 drivers in any of their 11,650 Linux states, so no state reaches that code; and a `msleep()` that does not sleep changes only how often a driver polls, which the judge counts as timing on purpose (Ferry makes no timing claims).

**Linux's own unit tests.** Three of Linux v6.8's tests check code the shim carries, and each
builds unmodified against the shim into one QNX program (`python3 ferry/tools/kunit.py`, results in
`results/kunit.json`):

| Test | What it checks | On QNX |
|---|---|---|
| `drivers/iio/test/iio-test-format.c` (KUnit) | the IIO core's value formatting | 6 of 6 cases pass |
| `lib/test_bits.c` (KUnit) | `GENMASK`, `GENMASK_ULL` and their compile-time check | 3 of 3 cases pass |
| `lib/test-kstrtox.c` (self-test) | `kstrto*` on 477 strings | no warning, as on Linux |

`ferry/shim/include/kunit/test.h` gives a KUnit test a `main()` that prints KTAP; the self-test's
`module_init` becomes its program and each wrong answer is a `WARN`, as in Linux's log. The IIO
test's first run failed one case: Ferry shifted negative `IIO_VAL_FRACTIONAL_LOG2` values towards
minus infinity, which the judge had never seen (now fixed; the 14 judged drivers that print such
values give the same results as before). For `test_bits.c` the shim took Linux's `GENMASK`, which
refuses at build time a constant low bit above the high one; all 233 drivers still build. Run
against each planted bug, the tests catch three: `iio-negative-micro`, `iio-fraction-negative-zero`
(which no judged state reaches) and `kstrto-rejects-newline`. The other eleven are in code they do
not call.

## The hwmon maintainer's tests

The judge compares QNX with Linux. Guenter Roeck, maintainer of Linux's hwmon subsystem, keeps
his own tests for these drivers: [module-tests](https://github.com/groeck/module-tests) (GPL-2.0;
the scripts are in `ferry/third_party/module-tests`). Each script loads registers into Linux's
`i2c-stub`, binds a driver and checks every sysfs file against the value the script expects.
`python3 ferry/tools/modtests.py` reads the scripts as data and does not run them. It puts the
same registers in Ferry's chip on both sides, binds the driver on Linux and on QNX, and applies
each script's checks to both. For this, Ferry's chip model has a third layout, `stub`, which
answers as `i2c-stub` does: one 16-bit word per register, of which a byte access uses the low
byte.

| | |
|---|---|
| Cases | 93 chips from 49 scripts (49 drivers): every case whose chip a judged driver supports. 26 more are skipped: 22 name a chip that no judged driver's id table has (a driver Ferry does not judge, or a chip added after v6.8), 2 need `i2c-stub`'s register banks, 2 could not be read as data |
| QNX against Linux | the same files in all 93. In lm87's three, `vrm` differs, from the Linux bug the judge already explains (fixed by 5b51ff0887b9) |
| The scripts' checks | 2,691: Linux v6.8 passes 2,529 and QNX the same 2,529. The files a script does not expect are the same 23 on both sides |

The 162 checks that fail, fail on Linux too. The tests follow mainline, not v6.8, and were run on
x86:

- 61 attributes were added to the drivers after v6.8.
- 18 are the same number printed another way (v6.8's emc1403 prints `%d000`).
- 15 depend on the test's `i2c-stub` mapping writes onto other registers, which mainline
  `i2c-stub` does not do (lm90).
- 12 depend on registers the test writes after the driver has bound; Ferry loads them before
  (ltc4261, max31790).
- 11 are `vrm` and `cpu0_vid`, which come from the CPU.
- 7 are attributes the driver hides in this state.
- 4 are off by one in ina238: v6.8 truncates where mainline rounds (`DIV_S64_ROUND_CLOSEST`, 0d9f596).
- 34 are other values (max16065 30, lm93 3, max31790 1), not traced here.

Results in `results/module-tests.json`, check by check, with each failure's reason.

## How far it reaches

`ferry/tools/reach.py` takes every I2C driver module in Linux v6.8's `drivers/iio` and
`drivers/hwmon` that is built from one source file (371 of the 376 I2C driver files there), and
compiles and links each one against the shim, unmodified. Results in `results/ferry-reach.json`.

| | drivers |
|---|---|
| build and link unchanged | **256**: 232 of them judged, 24 not ([Notes](#notes)) |
| stop at compile time | 91 |
| compile, but need a function the shim lacks | 24 |

Building is not working: only the judge shows that a driver behaves as on Linux. What it does
show is how much of the kernel's driver API the shim already covers, and what to add next. The
first thing each failing driver needs, by how many drivers need it:

| needs | drivers |
|---|---|
| `header linux/fs.h` | 4 |
| `ms_sensors_reset` | 4 |
| `header linux/gpio/driver.h` | 3 |
| `header linux/kthread.h` | 3 |
| `array type has incomplete element type '…'` | 3 |

The regulator, hwmon-vid and PMBus headers that stopped 62 drivers before are covered: the
PMBus core and hwmon-vid are Linux's own sources, compiled unchanged into the shim's
`libferry-linux.a` (see [Notes](#notes)). `sysfs_create_group()`, `sysfs_chmod_file()` and
`i2c_add_driver()` from a driver's own `module_init()` opened eight more (asb100, asc7621, lm78,
pcf8591, w83781d, w83791d, w83792d, w83795), all judged; Linux's IIO mounting matrix, copied
verbatim, opened three magnetometers (ak8974 and ak8975 judged, yamaha-yas530 see [Notes](#notes)).
Fourteen drivers that Kbuild splits in two modules, a core and its I2C glue, now link too: each
core (adxl313, adxl345, bme680, bmg160, bmc150_magn, fxas21002c, fxos8700, hmc5843, kxsd9, mma7455,
mpl115, ms5611, sps30, st_uvis25) is compiled unchanged into `libferry-linux.a`, as the PMBus core
is, and each is judged by its I2C module. st_uvis25 also needed regmap's read and write flag masks,
which the shim had refused until then rather than ignore. Three one-line header stubs
(`irqreturn.h`, `printk.h`, `dev_printk.h`) opened mc34vr500, also judged.
What is left is spread thin: no blocker stops more than
four drivers.

## Bring a driver over

1. **Check that it builds.** `python3 ferry/tools/reach.py` lists every I2C driver in v6.8's IIO and
   hwmon and says whether it builds against the shim, or what it needs first.
2. **Add it.** Copy its source, unchanged, under `ferry/third_party/linux/drivers/<subsystem>/` and
   add one line to `DRIVERS` in `ferry/tools/judge.py`: its I2C id, its address, its register
   layout, and any chip-ID bits its probe checks.
3. **Prove it.** `python3 ferry/tools/judge.py <driver> -n 50` runs it on Linux and on QNX against the
   same random chip states; `python3 ferry/tools/report.py` shows every difference, file by file
   and byte by byte.
4. **Run it.** On the target it is one program, `ferry-<driver> -b /dev/i2cN -a <address>`, which
   serves the driver's files at their Linux paths. Put it under SLM with its own secpol type (the
   [codelab](ferry/codelab/linux-i2c-drivers-on-qnx/linux-i2c-drivers-on-qnx.md) walks through it),
   and read it with anything that reads Linux sysfs.

## One application, both systems

Applications come over too. `ferry/tools/ferry-sensors.c` prints every hwmon and IIO reading in SI
units, the way lm-sensors' `sensors` does, using only the Linux sysfs ABI. Built once for Linux and
once for QNX, it gives the same printout on both, character for character
(`python3 ferry/tools/sensors_demo.py`: three drivers on one bus, on QNX each in its own
restricted secpol type, the same chip state on both sides, its registers set to room conditions):

```
$ ferry-sensors        # on QNX 8.0; Linux prints the same
tmp102-hwmon0
  temp1                             +23.500 C

1-0040-iio:device0
  in_humidityrelative               +44.998 %RH
  in_temp                           +24.228 C

bh1750-iio:device1
  in_illuminance                   +300.000 lux
```

## Another bus, the same driver

On a board only the bus changes. Ferry's drivers speak the I2C DDK's standard `DCMD_I2C_SEND` and
`DCMD_I2C_RECV`, so any QNX I2C master driver can carry them. To check this, Linux v6.8's bmp280
driver, three files and unchanged, runs on a second bus driver: `target/i2c-sim.c`, which we wrote
for another project, also on the I2C DDK. Its one chip is BMP280-compatible and computes its
registers from a physical truth with the datasheet's formulas: 23.5 to 26.5 C over 15 minutes,
996 to 1004 hPa over 10. So the driver is checked against the physics, not against Linux
(`python3 ferry/tools/ddk_demo.py`):

```
bmp280  26.330 C   999.760 hPa   truth  26.33 C   999.76 hPa   error 0.000 C 0.000 hPa
bmp280  26.330 C   999.760 hPa   truth  26.33 C   999.76 hPa   error 0.000 C 0.000 hPa
bmp280  26.330 C   999.769 hPa   truth  26.33 C   999.77 hPa   error 0.000 C 0.001 hPa
bmp280  26.330 C   999.769 hPa   truth  26.33 C   999.77 hPa   error 0.000 C 0.001 hPa
bmp280  26.330 C   999.769 hPa   truth  26.33 C   999.77 hPa   error 0.000 C 0.001 hPa
probe bound; through i2c-sim: 42 reads, 44 writes
```

Each reading is within 0.2 Pa (at most 0.14) and 0.001 C of the truth read just before or just after it. On
Ferry's own bus the same driver is judged against Linux: 50 of 50 states identical.

## Priorities, kept through the driver

Under Linux a sysfs read runs in the reader's own context, at the reader's priority. Under Ferry
the read is a QNX message to the driver's process, and QNX gives the server the client's priority:
the driver's thread runs at the priority of the reader it serves. When a higher-priority reader
waits behind a lower one, QNX raises the driver to the waiting reader's priority until the read
is done, so a low-priority read cannot hold a high-priority one back at low priority. The I2C bus
driver the driver calls inherits it as well. `python3 ferry/tools/prio_demo.py` shows this with
bh1750, whose read sleeps about 120 ms in the driver. Readers at priority 50, then 5, then both
together read `in_illuminance_raw`, while `pidin`, at priority 60, records every thread's priority:

```
idle: ferry-bh1750 at its own priority, 10
readers at 5: 43 samples of ferry-bh1750 serving a reader, at the reader's priority
readers at 5 50: 9 samples of ferry-bh1750 serving the priority-5 reader, at 50: the priority of the reader waiting
readers at 5 50: 37 samples of ferry-bh1750 serving a reader, at the reader's priority
readers at 50: 41 samples of ferry-bh1750 serving a reader, at the reader's priority
readers at 50: i2c-ferry, the bus driver it calls, at 50
readers at 5: i2c-ferry, the bus driver it calls, at 5
readers at 5 50: i2c-ferry, the bus driver it calls, at 5, 50
as QNX priority inheritance has it
```

No sample showed the driver at any other priority. Only priorities are recorded, not timing.
`pidin` does not list all threads at one instant, so each sample is two listings, used only when
they agree. Everything is in `results/prio-demo.json`.

## secpol, enforced

Each driver process has its own secpol type, and the policy `secpolgenerate` learned for it lets
it attach its own sysfs paths and nothing else. `ferry/secpol/enforce.sh` makes the type of
every judged driver restricted on the target. `python3 ferry/tools/secpol_demo.py` then
starts tmp102's driver in its own type, in si7020's, and as root:

```
si7020 in its own type           probe bound   read 6684
tmp102 in its own type           probe bound   read 23500
tmp102 in si7020's type          probe failed  ferry: cannot serve /sys/bus/i2c/devices/1-0048/name: Permission denied
tmp102 as root (unrestricted)    probe bound   read 23500
```

The same program binds as root and is refused in another driver's type: the policy, not the
program, is what stops it, and QNX logs the refusal in `/dev/secpolgenerate/errors` ("failed to
attach to path /sys/bus/i2c/devices/1-0048/name: no rule"). The crash demo runs with the types
restricted, and records each driver's type (`ferry-tmp102 runs as ferry_tmp102_t`). Results in
`results/secpol-demo.json`.

Enforcing the learned policy also showed what learning had missed. Under SLM a driver inherits
SLM's open log file, and with it a connection to the disk's filesystem, so the learned rules had no
`channel_connect:devb_t`; started from a shell, a restricted driver could not load its shared
libraries. The errors file named the rule, and the policy now has it.

Every judged driver has a type. `ferry/tools/secpol_gen.py` writes one for each of the other 230
into `ferry/secpol/ferry-judge.secpol`: it may attach exactly the sysfs files the judge saw that
driver serve in its judge and write-back runs, connect only to the bus and the filesystem, and
hold the abilities the learned types hold. With all 233 restricted,
`python3 ferry/tools/bench.py secpol --every --write` runs the bench's control again with each
driver started in its own type (`on -T ferry_<driver>_t`): 232 drivers, 2,320 states with
the write-back pass, each the same as Linux or explained as in the judge's run. The first full
run had two drivers differ on the bus, both in timing: adm1026 (3 states), whose 1 s data cache
ran out during the pass and was read again, and lidar-lite-v2 (1 state), whose 1 s runtime-PM
autosuspend fired between two reads (`w 62 65 0f`, `w 62 65 00`). Run again in their own types,
both were the same in 10 of 10 states, and Linux's own, read with a pause before each file (40 ms,
1100 ms), puts the same transactions on the bus with the same files. Before that, a first small
run found a fault in the generator, not in a driver: stts751 at 0x48 was refused its
`1-0048/name` (`Permission denied`), because the generator had treated a path in tmp102's learned
rule as allowed for every type.

Running several drivers on one bus, each in its own type, found a fault in Ferry's shim. A driver
takes the first free device number (`iio:deviceN`, `hwmonN`), as Linux's `ida_alloc()` gives it,
and the shim found that number by opening each `name` file in turn. In its own type a driver may
not connect to another driver's process, so the open failed with `EPERM`, the shim took the number
as free, and a second driver served its files on top of the first one's: bh1780 over bh1750 at
`iio:device0`, lm80 over adm1021 at `hwmon0`. The shim now reads the directory listing, which
QNX's process manager answers, so no driver has to reach another: the connection to si7020's
process that learning had given tsl2561 is gone from the policy. Since the number depends on the
order drivers start in, the generated types allow their file names in any device directory.
`python3 ferry/tools/sensors_demo.py` starts its three drivers each in its own restricted type:
bh1750 becomes `iio:device1`, the printout is the same as Linux's, and the policy refuses nothing.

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

| QNX technology | What Ferry does with it | Where |
|---|---|---|
| **Resource managers** | every sysfs file of every driver is served by that driver's own process, at its Linux path | `ferry/shim/src/serve.c`: `dispatch_create()`, `iofunc_func_init()`, `resmgr_attach()` per file |
| **I2C DDK** | the bus is a standard QNX I2C master driver, so drivers use the standard `DCMD_I2C_*` devctls; on a board only the bus process would change | `ferry/qnx/i2c-ferry.c` and `target/i2c-sim.c`: `i2c_master_getfuncs()` for `libi2c-master`; the client side in `ferry/shim/src/i2c.c` (`DCMD_I2C_SEND`, `DCMD_I2C_RECV`) |
| **SLM** (System Launch and Monitor) | runs drivers as components with `<SLM:repair>restart</SLM:repair>`; when the v6.8 IIO bug kills tsl2561, SLM logs the signal and restarts it while the other drivers keep serving | `ferry/tools/crash_demo.py`: `slm_component()` writes the configuration |
| **secpol** | each driver runs in its own type (`<SLM:type>ferry_<driver>_t</SLM:type>`); `secpolgenerate` learned what each one needs: attach its own sysfs paths and connect to the bus process. `ferry/tools/secpol_gen.py` gives every other judged driver a type from the file names the judge saw it serve, in any IIO or hwmon device directory, so several drivers run side by side, each in its own type. `ferry/secpol/enforce.sh` makes all 233 restricted; then a driver started in another driver's type is refused its paths (`Permission denied`), the crash demo runs as before, and every driver judged again in its own restricted type is the same as before | `ferry/secpol/ferry-drivers.secpol`, `ferry/secpol/ferry-judge.secpol`, `results/secpol-demo.json`, `results/ferry-bench/secpol/` |
| **Message passing, priority inheritance** | a sysfs read is a message to the driver's process, which runs at the reader's priority, raised to that of a higher-priority reader waiting; the bus driver behind it too | `ferry/shim/src/serve.c` (one `dispatch_block()` thread, no fixed-priority channel); `ferry/tools/prio_demo.py` |
| **procmgr abilities** | once probe is done, a driver process drops every ability it holds | `ferry/shim/src/main.c`: `drop_abilities()` calls `procmgr_ability()` |

## Run it

- **QNX**: QNX 8.0 (QNX Software Development Platform 8.0, the free non-commercial licence).
- **Target**: QEMU, `aarch64le`: the `virt-7.2` machine with a Cortex-A57, booting an image made by
  `mkqnximage --type=qemu --arch=aarch64le` (`env/build-image.sh`, `env/boot-qemu.sh`).
- **Toolchain**: `qcc -Vgcc_ntoaarch64le` (gcc 12.2.0) from SDP 8.0, run in a `linux/amd64` Docker
  container (`env/Dockerfile`), so it works on an Apple Silicon Mac too. The bus driver links
  `libi2c-master` from the I2C DDK (package `com.qnx.qnx800.target.bsp.i2c`).
- **Linux side** (the judge's reference): a Linux VM with headers for its kernel (Colima, Ubuntu,
  kernel 6.8 here).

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
python3 ferry/tools/kunit.py --mutants              # Linux's own unit tests on QNX, and against each planted bug
python3 ferry/tools/report.py                       # results/ferry-report.html: every state, Linux and QNX side by side
python3 ferry/tools/crash_demo.py                   # fault isolation under SLM
python3 ferry/tools/sensors_demo.py                 # one application, the same printout on both systems
python3 ferry/tools/modtests.py                     # the hwmon maintainer's tests, on Linux and on QNX
python3 ferry/tools/ddk_demo.py                     # bmp280 on a second DDK bus, against its physical truth
python3 ferry/tools/prio_demo.py                    # the driver runs at its reader's priority (QNX only)
ferry/secpol/enforce.sh && python3 ferry/tools/secpol_demo.py   # secpol enforced: each driver only its own paths
python3 ferry/tools/bench.py secpol --every --write             # every driver judged again in its own restricted type
```

Add a driver: put its v6.8 source under `ferry/third_party/linux/drivers/<subsystem>/` and add a line
to `DRIVERS` in `ferry/tools/judge.py` (its I2C id, address, register layout, and any chip-ID bits
its probe checks).

## Notes

- The comparison with Linux is about correctness only: the same files, the same bytes. Ferry
  publishes no timing or performance figures.
- 24 of the 256 drivers that build are not judged. Nine because their probe needs what neither a
  `new_device` client nor a stored chip image gives: an interrupt (si1133, cm36651), a device-tree
  property (max9611), a regulator with a voltage (max5821, mcp4728), or a chip that answers a
  handshake (stk8312, rfd77402, si1145, nau7802).
- Thirteen are PMBus drivers. Eleven read the chip's identity with
  SMBus block reads at probe (adm1275, bpa-rs600, fsp-3y, ir35221, ir36021, lt7182s, max16601,
  pim4328, pxe1610, stpddc60, ucd9200). QNX 8.0's I2C master interface has no message for a block
  read: `DCMD_I2C_RECV` takes its length up front, and an SMBus block read learns its length from
  the chip's first byte. So Ferry does not offer `I2C_FUNC_SMBUS_READ_BLOCK_DATA`, the judge's
  Linux adapter does not either, and these drivers fail probe on both sides. mpq7932 takes its
  page count from device-tree match data. ltc4286 is left out because v6.8's driver does not import
  the `PMBUS` symbol namespace and does not link as a module (fixed upstream in a9d2fbd3ad0e).
- atxp1 asks `vid_which_vrm()` for the CPU's VRM version, which hwmon-vid reads from x86 CPU
  identification; on ARM it is 0 and the driver refuses to probe, on both sides.
- yamaha-yas530 builds against the shim, but not against the reference kernel's headers: their
  `clamp()` asserts at compile time that its low limit is not above its high one, and the
  driver's `clamp_val(..., -BIT(13), BIT(13) - 1)` negates an unsigned `BIT()`. With no Linux
  module to compare against, it is not judged.
- Three of the split drivers rarely or never bind, on both sides, for reasons in their own code.
  adxl345's probe takes its chip data from `device_get_match_data()`, which a `new_device` client,
  having no firmware node, does not have: the data in its I2C id table goes unused (in
  torvalds/master too). sps30 and ms5611 check a CRC over what they read, which a random chip
  image passes by chance only (ms5611 in 4 of 50 states, sps30 in none).
- The PMBus core (`pmbus_core.c`) and hwmon-vid are Linux's own libraries. On QNX they are compiled
  unchanged into `libferry-linux.a`; on Linux they are built as modules from the same sources. The
  reference kernel has `CONFIG_DEBUG_FS`, and the PMBus core's debugfs setup reads the chip, so on
  QNX the core is built with debugfs too (the files are created, nothing serves them). The PMBus
  drivers' regulator options, built into the reference kernel, are off on both sides: QNX has no
  regulator framework, and registering a regulator reads the chip.
- `ferry/third_party/linux` and `ferry/shim/` contain Linux kernel code and are GPL-2.0, as is the rest of
  `ferry/`. See `ferry/third_party/linux/COPYING`.
