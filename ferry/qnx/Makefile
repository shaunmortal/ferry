# Ferry's QNX side for the QNX 8.0 target.
#   make        build for aarch64le (inside qnx-build: env/run.sh ferry/qnx/build.sh)
ARCH   ?= aarch64le
OUT    := build/$(ARCH)
QCC    := qcc -Vgcc_nto$(ARCH)
CFLAGS := -O2 -g -std=gnu11 -Wall -Wextra -Werror
CHIP   := ../chip
SIM    := ../../target

all: $(OUT)/i2c-ferry $(OUT)/ferry-i2ctest $(OUT)/ferry-cat $(OUT)/ferry-sensors $(OUT)/i2c-sim $(OUT)/simctl

$(OUT)/ferry-cat $(OUT)/ferry-sensors: $(OUT)/%: ../tools/%.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $<

# --wrap: i2c-ferry.c sets the default bus unit (see __wrap__i2c_options).
$(OUT)/i2c-ferry: i2c-ferry.c $(CHIP)/fchip.c $(CHIP)/fchip.h | $(OUT)
	$(QCC) $(CFLAGS) -I$(CHIP) -Wl,--wrap=_i2c_options -o $@ i2c-ferry.c $(CHIP)/fchip.c \
		-l:libi2c-master.a -lsecpol

# a second bus, from our other project: an I2C DDK driver for one BMP280-compatible chip that
# computes its registers from a physical truth (tools/ddk_demo.py)
$(OUT)/i2c-sim: $(SIM)/i2c-sim.c $(SIM)/sim280.c $(SIM)/sim280.h | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $(SIM)/i2c-sim.c $(SIM)/sim280.c -l:libi2c-master.a -lsecpol -lm

$(OUT)/simctl: $(SIM)/simctl.c $(SIM)/sim280.c $(SIM)/sim280.h | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $(SIM)/simctl.c $(SIM)/sim280.c -lm

$(OUT)/ferry-i2ctest: ferry-i2ctest.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $<

$(OUT):
	mkdir -p $@

clean:
	rm -rf build

.PHONY: all clean
