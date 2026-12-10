# Ferry's QNX side for the QNX 8.0 target.
#   make        build for aarch64le (inside qnx-build: env/run.sh ferry/qnx/build.sh)
ARCH   ?= aarch64le
OUT    := build/$(ARCH)
QCC    := qcc -Vgcc_nto$(ARCH)
CFLAGS := -O2 -g -std=gnu11 -Wall -Wextra -Werror
CHIP   := ../chip

all: $(OUT)/i2c-ferry $(OUT)/ferry-i2ctest $(OUT)/ferry-cat

$(OUT)/ferry-cat: ../tools/ferry-cat.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $<

# --wrap: i2c-ferry.c sets the default bus unit (see __wrap__i2c_options).
$(OUT)/i2c-ferry: i2c-ferry.c $(CHIP)/fchip.c $(CHIP)/fchip.h | $(OUT)
	$(QCC) $(CFLAGS) -I$(CHIP) -Wl,--wrap=_i2c_options -o $@ i2c-ferry.c $(CHIP)/fchip.c \
		-l:libi2c-master.a -lsecpol

$(OUT)/ferry-i2ctest: ferry-i2ctest.c | $(OUT)
	$(QCC) $(CFLAGS) -o $@ $<

$(OUT):
	mkdir -p $@

clean:
	rm -rf build

.PHONY: all clean
