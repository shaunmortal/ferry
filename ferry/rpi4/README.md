# A simulated Raspberry Pi 4, with QNX's own BSP

Everywhere else in Ferry the bus is ours: `i2c-ferry`, a DDK bus driver holding Ferry's chip
models. Here neither the bus driver nor the chips are Ferry's:

- **Board:** QEMU's `raspi4b` machine (QEMU 11.1.4), a model of the Raspberry Pi 4's SoC.
- **OS image:** made from QNX's Raspberry Pi 4 BSP (`com.qnx.qnx800.bsp.hw.raspberrypi_bcm2711_rpi4`
  0.4.0, build 837): its startup, its mini-UART console driver and its I2C driver,
  `i2c-bcm2711`, on BSC1 (`/dev/i2c1`).
- **Chips:** models written by QEMU's developers, attached to BSC1: tmp105, tmp421, dps310,
  isl69260, max34451 and max31785.
- **Drivers:** the same `ferry-<driver>` programs the judge runs, unchanged: lm75, tmp421,
  dps310, isl68137, max34440 and max31785.

## Result

[`results/rpi4/run.txt`](../../results/rpi4/run.txt):

- All six drivers bind.
- Eight values set in QEMU's models read back exactly as each driver's own scaling says. For
  example, tmp105 set to 31250 m°C reads 31250. isl69260's VOUT word 900 reads 900 mV (PMBus
  direct format, R=3).
- tmp421 reads 45063 for 45125 m°C. QEMU stores 45.125 °C as 11551/256 °C, and the driver drops
  the 4 low status bits, which gives 11536/256 °C = 45062.5, rounded to 45063.
- dps310 and max31785 have no settable value in QEMU, so for them only binding is checked.
- All 688 files the six drivers serve are in
  [`results/rpi4/files.txt`](../../results/rpi4/files.txt).

## What had to change, and why

**Startup.** The BSP's build file starts `startup-bcm2711-rpi4` with `-W` (watchdog). QEMU
resets the machine as soon as the watchdog is armed, so [`ferry-rpi4.build`](ferry-rpi4.build)
leaves `-W` out. It also leaves out PCI, USB, SD, SPI and network, which this test does not use.

**QNX's I2C driver.** It is rebuilt from the BSP's source (Apache-2.0) with
[`i2c-bcm2711-qemu.patch`](i2c-bcm2711-qemu.patch). The patch is needed because QEMU's model of
the BCM2711 I2C controller (`hw/i2c/bcm2835_i2c.c`) differs from the chip:

1. QEMU starts a transfer whenever a write to the control register has I2CEN set; the chip starts
   one only on ST. So the patched driver sets I2CEN only together with ST, and turns the
   interrupts on in that same write. The original driver writes I2CEN while resetting and when
   it enables or disables interrupts.
2. QEMU drops bytes written to the FIFO before a transfer starts; the chip keeps them. So the
   patched driver starts the write first and fills the FIFO from the TXW interrupt.
3. In QEMU a transfer ends inside the register write that starts it, so the interrupt thread
   signals completion before the caller has begun to wait. The original driver waits on its
   condition variable without checking whether the transfer is already over, so it times out.
   The patched driver checks first. With this one change taken out, no driver binds.

Ferry's programs and QEMU's chip models are not changed. QEMU's model has no repeated start
(a write, a stop, then the read), which these chips do not need.

## What it shows, and what it does not

**It shows** that the drivers need nothing from the bus but QNX's standard I2C devctls. They ran
on a bus driver Ferry did not write, against chips Ferry did not write.

**It does not show** that they work on a board. Here the SoC, the I2C controller and the chips
are all QEMU's models, and QNX's I2C driver needed the changes above to fit QEMU's controller.
On a real Pi 4 the BSP's driver would run as shipped; that has not been tried.

## Run it

1. Install the BSP. It needs your myQNX login, and is about 23 MB:
   ```
   env/run.sh env/qsc-rpi4.sh
   ```
2. Build the Raspberry Pi 4's device tree from an upstream Linux tree, on the Mac (clang and
   Homebrew's `dtc`):
   ```
   cd <linux> && clang -E -nostdinc -undef -D__DTS__ -x assembler-with-cpp -I include \
     -I arch/arm64/boot/dts -I arch/arm64/boot/dts/broadcom -I scripts/dtc/include-prefixes \
     arch/arm64/boot/dts/broadcom/bcm2711-rpi-4-b.dts -o /tmp/rpi4.dts &&
   dtc -q -I dts -O dtb -o <ferry>/env/out/rpi4/bcm2711-rpi-4-b.dtb /tmp/rpi4.dts
   ```
3. Build the image. This unpacks the BSP into `env/out/rpi4/bsp`, which git ignores:
   ```
   env/run.sh ferry/rpi4/build.sh
   ```
4. Boot it and check the readings, which takes a minute or two:
   ```
   ferry/rpi4/run.py
   ```
   It exits 0 when all six drivers bind and all eight values are as expected.
