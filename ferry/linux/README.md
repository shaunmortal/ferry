# ferry/linux: ferry_i2c kernel module

The Linux side of Ferry's differential test: an I2C adapter ("ferry") whose chips are served
by the shared model in `../chip/fchip.[ch]`, the same code the QNX bus driver uses. The
adapter advertises `I2C_FUNC_I2C | I2C_FUNC_SMBUS_EMUL`, so the i2c core turns SMBus calls
into plain transfers, as on a real controller.

## Build and load (in the Colima VM; needs `linux-headers-$(uname -r)`, `build-essential`)

    make                      # copies sources into build/, builds build/ferry_i2c.ko
    sudo insmod build/ferry_i2c.ko chips=0x40:byte,0x48:word
    make clean

`chips`: up to 8 `0xNN:byte` (FCHIP_BYTE) or `0xNN:word` (FCHIP_WORD) entries. Messages to
any other address NAK (`-ENXIO`); `I2C_M_RECV_LEN` gives `-EOPNOTSUPP`.

## debugfs: /sys/kernel/debug/ferry/

- `bus`: adapter number (use `/sys/bus/i2c/devices/i2c-<bus>/new_device`).
- `chip-0xNN`: binary state image, 256 bytes (byte mode) or 512 bytes big-endian (word mode).
  Write it in one write at offset 0 (a shorter prefix sets only those bytes); this also resets
  the register pointer.
- `log`: one line per message: `w 40 e3`, `r 40 66 34`, `n 50` (NAK). Write anything to
  clear. Capped at 256 KiB, then a final `overflow` line.

## Example: si7020 at 0x40

    B=$(sudo cat /sys/kernel/debug/ferry/bus)
    sudo modprobe si7020
    echo si7020 0x40 | sudo tee /sys/bus/i2c/devices/i2c-$B/new_device
    python3 -c "import sys; i=bytearray(256); i[0xE3]=0x66; i[0xE4]=0x34; sys.stdout.buffer.write(i)" \
      | sudo dd of=/sys/kernel/debug/ferry/chip-0x40 bs=4096
    cat /sys/bus/i2c/devices/$B-0040/iio:device*/in_temp_raw     # 6541
    sudo cat /sys/kernel/debug/ferry/log                         # w 40 e3 / r 40 66 34

Note: the tmp102 driver switches the chip to extended (13-bit) mode at probe, so it reads
word 0 as value/128: 0x0c80 is 25.000 C, 0x1900 is 50.000 C.
