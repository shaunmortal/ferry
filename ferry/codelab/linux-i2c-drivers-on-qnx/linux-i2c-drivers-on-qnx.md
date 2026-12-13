id: linux-i2c-drivers-on-qnx
title: Run Unmodified Linux I2C Sensor Drivers on QNX 8.0
summary: Build a Linux v6.8 sensor driver, unchanged, into its own QNX resource manager, read its sysfs files on QNX, supervise it with SLM, and check it against Linux byte for byte.
categories: Porting & Open Source, Camera & Sensors
tags: advanced
platforms: QEMU
published: 2026-12-14
featured: false
status: published
authors: Ayush Kumar
feedback_link: https://github.com/qnx/codelabs/issues

# Run Unmodified Linux I2C Sensor Drivers on QNX 8.0

## Overview
Duration: 3:00

Linux has hundreds of small I2C sensor drivers: temperature, humidity, light, pressure. Each one
is a few hundred lines of careful, reviewed code. In this codelab you run such drivers on QNX 8.0
**without changing a line of them**, using Ferry.

Ferry compiles each Linux driver against a small shim into its own QNX program. That program is a
**resource manager**: it serves the driver's sysfs files at the same paths they have on Linux, for
example `/sys/bus/iio/devices/iio:device0/in_temp_raw`. Apps read them exactly as they would on
Linux. A driver that crashes takes down its own process and nothing else.

![The same Linux driver source runs as a kernel module on Linux and as its own resource manager on QNX 8.0; both buses talk to one simulated chip, and a judge compares what the two serve.](how-it-works.png)

### What you'll build

- A simulated I2C bus, written with the QNX I2C DDK, with one simulated chip on it.
- The Linux v6.8 `si7020` humidity and temperature driver running as a QNX process.
- The same driver supervised by QNX's System Launch and Monitor (SLM), in its own secpol type.
- A security policy that lets each driver reach its own sysfs paths and nothing else.

### What you'll learn

- How a Linux I2C driver is shaped (`probe()`, an id table, sysfs attributes).
- How a resource manager can stand in for sysfs.
- How SLM restarts a driver that dies, while the others keep running.
- How secpol learns what a driver needs, and then enforces it.
- How to check that a port behaves exactly like the original.

### What you'll need

- QNX SDP 8.0 with a QNX Everywhere (non-commercial) licence, on a Linux host or container.
- A QNX 8.0 aarch64 target you can reach over ssh. QEMU is enough; no sensor hardware is needed.
- The Ferry sources: `git clone https://github.com/shaunmortal/ferry ferry-src`.
- Optional, for the last step: a Linux VM with headers for its running kernel.

## How a Linux I2C driver is shaped
Duration: 5:00

Open `ferry/third_party/linux/drivers/iio/humidity/si7020.c`. Every I2C sensor driver has the same three
parts:

```c
static int si7020_probe(struct i2c_client *client)      /* 1. probe: find and set up the chip */
{
	...
	ret = i2c_smbus_write_byte(client, SI7020CMD_RESET);
	...
	return devm_iio_device_register(&client->dev, indio_dev);   /* 3. publish its files */
}

static const struct i2c_device_id si7020_id[] = {          /* 2. the chips it handles */
	{ "si7020", 0 },
	{ "th06", 0 },
	{ }
};
```

The driver never touches hardware directly. It calls the I2C core (`i2c_smbus_*`, `i2c_transfer`),
the IIO or hwmon core to publish values, and a handful of kernel services: memory, locks, delays,
runtime power management.

That is what Ferry's shim (`ferry/shim/`) provides on QNX:

| The driver calls | On QNX it becomes |
|---|---|
| `i2c_transfer()`, `i2c_smbus_*()` | `DCMD_I2C_SEND` / `DCMD_I2C_RECV` devctls on `/dev/i2cN` |
| `devm_iio_device_register()`, `hwmon_device_register_with_info()` | files served by `resmgr_attach()`, one per attribute |
| `mutex_lock()`, `msleep()`, workqueues | POSIX threads and timers |
| runtime PM, `devm_*` cleanup | the same rules as Linux v6.8, ported |

Positive
: The shim is built with the same code-generation flags as the Linux kernel (`-fno-strict-overflow`,
`-fno-strict-aliasing`, zeroed stack variables) so the driver's C means the same thing on both systems.

## Build the bus and the driver
Duration: 10:00

Set up the SDP environment, then build Ferry's QNX programs and the shim with every driver:

```bash
source ~/qnx800/qnxsdp-env.sh
cd ferry-src
make -C ferry/qnx            # i2c-ferry (the bus), ferry-cat, ferry-i2ctest
make -C ferry/shim           # one ferry-<driver> per Linux driver
ferry/strip.sh               # stripped copies and their runtime libraries in ferry/build-target
```

`ferry/qnx/i2c-ferry` is a standard QNX I2C master driver built on the DDK (`libi2c-master`). Instead
of a controller it has simulated chips, so you can run everything on QEMU. On a board, only this
one program would be replaced by the board's real I2C driver; the drivers stay the same.

Copy the programs to the target:

```bash
scp -r ferry/build-target root@<target>:/tmp/ferry
```

## Start the bus and a chip
Duration: 5:00

On the target, start the bus with two chips: an 8-bit-register chip at address `0x40` for the
driver, and a 16-bit-register chip at `0x48` that the bus self-test uses:

```bash
export LD_LIBRARY_PATH=/tmp/ferry
/tmp/ferry/i2c-ferry -c 0x40:byte,0x48:word &
waitfor /dev/ferry/log 5
/tmp/ferry/ferry-i2ctest /dev/i2c9
```

`ferry-i2ctest` talks to the bus with the standard `DCMD_I2C_*` devctls and prints `PASS`.

The chip's registers are a file, `/dev/ferry/chip-0x40`, 256 bytes. Give the si7020 a temperature:
the driver sends command `0xE3` and reads two bytes, so put `0x67 0x8C` at offset `0xE3` (227):

```bash
dd if=/dev/zero of=/tmp/si7020.bin bs=256 count=1
printf '\147\214' | dd of=/tmp/si7020.bin bs=1 seek=227 conv=notrunc
dd if=/tmp/si7020.bin of=/dev/ferry/chip-0x40 bs=256 count=1
```

Every message on the bus is logged in `/dev/ferry/log`, one line each: `w 40 e3`, `r 40 67 8c`.

## Run the Linux driver on QNX
Duration: 5:00

Empty the bus log, so it shows only what the driver does, then start the driver. `-b` is the bus,
`-a` the address, `-n` the chip name from the id table:

```bash
echo > /dev/ferry/log
/tmp/ferry/ferry-si7020 -b /dev/i2c9 -a 0x40 -n si7020 &
waitfor /sys/bus/iio/devices/iio:device0/name 10
ls /sys/bus/iio/devices/iio:device0/
cat /sys/bus/iio/devices/iio:device0/in_temp_raw
```

You see the files the driver creates on Linux, served by the `ferry-si7020` process:

```
in_humidityrelative_offset  in_humidityrelative_scale  in_temp_offset  name
in_humidityrelative_raw     in_temp_raw                in_temp_scale
```

`in_temp_raw` is `6627`: the driver read `0x678C` and shifted it right by two, as on Linux. With
`in_temp_offset` (-4368) and `in_temp_scale` (10.725097656), that is (6627 - 4368) x 10.725097656
= 24228 millidegrees, 24.2 C.

Look at what the driver did on the bus:

```bash
cat /dev/ferry/log
```

Every write and read the Linux driver made is there, byte for byte: the reset command, then the
temperature command and the chip's two-byte answer.

```
w 40 fe
w 40 e3
r 40 67 8c
```

Positive
: Change the chip while the driver runs (the `dd` step with other bytes) and read `in_temp_raw`
again: the driver asks the chip each time, so you see the new value.

## Supervise drivers with SLM
Duration: 10:00

A driver is now an ordinary QNX process, so QNX's System Launch and Monitor can start it, watch it
and restart it. Stop the driver you started by hand (`slay ferry-si7020`), then save this SLM
configuration as `/tmp/ferry/ferry-slm.xml`:

```xml
<SLM:system>
  <SLM:component name="si7020">
    <SLM:command>/tmp/ferry/ferry-si7020</SLM:command>
    <SLM:args>-b /dev/i2c9 -a 0x40 -n si7020</SLM:args>
    <SLM:type>ferry_si7020_t</SLM:type>
    <SLM:envvar>LD_LIBRARY_PATH=/tmp/ferry</SLM:envvar>
    <SLM:stderr>/dev/null</SLM:stderr>
    <SLM:waitfor wait="pathname" polltime="100:20000">/sys/bus/iio/devices/iio:device0/name</SLM:waitfor>
    <SLM:repair>restart</SLM:repair>
  </SLM:component>
</SLM:system>
```

- `<SLM:repair>restart</SLM:repair>`: if the process dies, SLM starts it again.
- `<SLM:type>`: on a system that runs a security policy, each driver gets its own type. Run under
  `secpolgenerate`, the system learns exactly what that type needs: here, to attach its own sysfs
  paths and to connect to the bus process. Nothing else.

Start SLM and look at the component:

```bash
/tmp/ferry/slm -R 10/min /tmp/ferry/ferry-slm.xml &
waitfor /sys/bus/iio/devices/iio:device0/name 20
/tmp/ferry/slmctl "active -v"
```

Now kill the driver the hard way, `slay -s SIGSEGV ferry-si7020`, and run `slmctl "active -v"` again.
SLM reports `Component 'si7020' (pid ...) terminated by uncaught signal 11`, the component has a new
pid, and `/sys/bus/iio/devices/iio:device0/in_temp_raw` answers again.

Positive
: Ferry's `tools/crash_demo.py` does this with three drivers and a real bug: Linux v6.8's IIO core
calls a missing callback through a NULL pointer when you read a tsl2561 event file. On Linux that
is a kernel oops. On QNX one process dies, SLM restarts it, and the other two drivers never stop.

## Lock the driver down with secpol
Duration: 10:00

This step needs a target image made with `mkqnximage --secpol=open`. On such an image
`secpolgenerate` runs the security policy: every type is unrestricted unless
`/data/var/secpol/config` says otherwise, and it records what each type does.

While SLM runs si7020 in `ferry_si7020_t`, read a few of its files, then ask what the type used:

```bash
cat /dev/secpolgenerate/policy
```

The rules for `ferry_si7020_t` say what a driver process needs, and nothing more: to attach its
own sysfs paths, to connect to the bus process and to the filesystem it loads its libraries from,
and a few abilities a resource manager uses.

```
allow_attach ferry_si7020_t {
    /sys/bus/i2c/devices/1-0040/name
    /sys/bus/iio/devices/iio:device0/in_temp_raw
    ...
};
allow ferry_si7020_t self:ability {
    pathspace
    channel_connect:user_root_t,devb_t
    ...
};
```

Ferry keeps the learned rules of three drivers in `ferry/secpol/ferry-drivers.secpol`. Compile
them on the host and install them where `secpolgenerate` loads its policy at boot:

```bash
secpolcompile -o secpol.bin ferry/secpol/ferry-drivers.secpol
scp secpol.bin root@<target>:/data/var/secpol/secpol.bin
```

If your image was built with `--policy`, a policy is already there: compile your policy file and
Ferry's together, as `ferry/secpol/enforce.sh` does. Then, on the target, make the drivers' types
restricted, and reboot so that `secpolgenerate` reads its config again:

```bash
echo "type ferry_si7020_t restricted" >> /data/var/secpol/config
echo "type ferry_tmp102_t restricted" >> /data/var/secpol/config
sync
```

After the reboot, start the bus and load the chip as in "Start the bus and a chip". Then start
the si7020 driver in its own type, and once more in tmp102's:

```bash
export LD_LIBRARY_PATH=/tmp/ferry
on -T ferry_si7020_t /tmp/ferry/ferry-si7020 -b /dev/i2c9 -a 0x40 -n si7020 &
waitfor /sys/bus/iio/devices/iio:device0/name 20
cat /sys/bus/iio/devices/iio:device0/in_temp_raw
slay ferry-si7020
on -T ferry_tmp102_t /tmp/ferry/ferry-si7020 -b /dev/i2c9 -a 0x40 -n si7020
```

In its own type the driver binds and answers. In tmp102's type, QNX refuses it the first path it
asks for:

```
ferry: cannot serve /sys/bus/i2c/devices/1-0040/name: Permission denied
```

Started as root, whose type is unrestricted, the same program binds again: what stops it is the
policy, not the program. QNX also writes down every refusal:

```bash
cat /dev/secpolgenerate/errors
```

```
<date> <time> ferry-si7020 (pid:... type:ferry_tmp102_t) failed to attach to path /sys/bus/i2c/devices/1-0040/name: no rule
```

Positive
: `secpolgenerate` learns only what it sees. Under SLM, a driver inherits SLM's open log file, and
with it a connection to the filesystem, so the learned rules first lacked `channel_connect:devb_t`;
started from a shell, the restricted driver could not load `libubsan.so.1`. The errors file named
the missing rule. Learn a policy, then test it the way the program will really be started.

Positive
: `python3 ferry/tools/secpol_demo.py` runs these cases from the host, and Ferry's crash demo runs
with every driver in its own restricted type.

## Check it against Linux
Duration: 10:00

A port is only useful if it behaves like the original. Ferry's judge runs the **same driver
source** on Linux (as a module, on a Linux twin of the bus that shares the chip model,
`ferry/chip/fchip.c`) and on QNX, with the same random chip contents on both, and compares every
file and every byte on the bus.

On the Linux VM, build the Linux side once:

```bash
make -C ferry/linux          # ferry_i2c.ko, the reference modules, ferry-cat
```

Then, from the host, judge a driver on 50 random chip states. The judge, as it ships, reaches the
Linux VM with `colima ssh` and the QNX target with `env/qnx-ssh.sh`; change those two commands in
`judge()` for your setup.

```bash
python3 ferry/tools/judge.py si7020 -n 50
```

```
si7020: 50/50 states identical
```

Random register contents also push drivers down paths real chips rarely take. Both sides run the
same UBSAN checks (the kernel's on Linux, gcc's on QNX), so an out-of-bounds index is reported at
the same source line on Linux and on QNX:

```bash
python3 ferry/tools/judge.py tmp006 -n 10
```

```
tmp006: 7/10 states identical, 3 more differ only after undefined behaviour both sides caught
  sanitizer, both sides: index out of bounds at tmp006.c:114 (state 0: index 7 out of bounds for type 'int [5][2]')
```

That is a real bug in the Linux driver: the sampling-frequency table has 5 rows and the chip's
field has 3 bits.

Linux's own unit tests run too. The KUnit test with which Linux checks the IIO core's value
formatting, `drivers/iio/test/iio-test-format.c`, builds unmodified against Ferry's shim into one
QNX program. On the target:

```bash
/tmp/ferry/ferry-kunit-iio-test-format
```

```
    ok 4 iio_test_iio_format_value_fractional_log2
    ok 5 iio_test_iio_format_value_multiple
    ok 6 iio_test_iio_format_value_integer_64
# iio-format: pass:6 fail:0 skip:0 total:6
```

Its first run under Ferry failed case 4: the shim rounded negative values towards minus infinity,
and Linux rounds them towards zero. None of the judge's random states had reached that code.

## Congratulations
Duration: 1:00

You ran an unmodified Linux driver on QNX 8.0 as its own resource manager, supervised it with
SLM, locked it down with secpol, and checked it against Linux byte for byte.

### Where to go next

- Add a driver: put its Linux source under `ferry/third_party/linux/drivers/` and one line in
  `DRIVERS` in `ferry/tools/judge.py` (its id, address and register layout).
- On a board, replace `i2c-ferry` with the board's I2C driver; the drivers do not change.
- `python3 ferry/tools/report.py` turns the judge's results into one web page with every state,
  Linux and QNX side by side.
