# Ferry's shim: each Linux driver in third_party/linux becomes a QNX program, ferry-<driver>.
#   make     every driver in third_party/linux (inside qnx-build: env/run.sh ferry/shim/build.sh)
ARCH    ?= aarch64le
OUT     := build/$(ARCH)
QCC     := qcc -Vgcc_nto$(ARCH)
LINUX   := ../third_party/linux/drivers
# the reference kernel's own code-generation flags (top-level Makefile): signed overflow wraps,
# no type-based aliasing, NULL checks kept, char unsigned; CONFIG_INIT_STACK_ALL_ZERO; and its
# UBSAN (scripts/Makefile.ubsan for UBSAN_BOUNDS_STRICT, _SHIFT, _BOOL, _ENUM), which reports
# and goes on, as the kernel's does
SAN     := -fsanitize=bounds-strict,shift,bool,enum
KFLAGS  := -fno-strict-overflow -fno-strict-aliasing -fno-delete-null-pointer-checks -funsigned-char \
           -ftrivial-auto-var-init=zero $(SAN)
# warnings: -Wall less the ones v6.8's default build turns off (scripts/Makefile.extrawarn, CC_NO_ARRAY_BOUNDS)
CFLAGS  := $(KFLAGS) -O2 -g -std=gnu11 -Wall -Wno-unused-function -Wno-pointer-sign -Wno-unused-const-variable -Werror=implicit-function-declaration -Iinclude \
           -Wno-unused-but-set-variable -Wno-maybe-uninitialized -Wno-array-bounds
SHIM    := $(patsubst src/%.c,$(OUT)/shim/%.o,$(wildcard src/*.c))
# a driver built from several files is one program, linked from all of them (Kbuild makes bmp280
# two modules, the core with its regmap and the I2C glue; one process holds both here)
bmp280-objs := bmp280-core bmp280-regmap bmp280-i2c
# Linux's own driver libraries, unmodified, in one archive every driver links: a driver takes only
# the members it uses (hwmon-vid's VID decoding, the PMBus core, and the core of each driver Kbuild
# splits in two modules, the core and its I2C glue, as here: ferry-<driver>_i2c links its core)
SPLIT   := adxl313_core bme680_core mma7455_core bmg160_core sps30 fxos8700_core bmc150_magn hmc5843_core ms5611_core \
           adxl345_core kxsd9 fxas21002c_core st_uvis25_core mpl115
LIBS    := hwmon-vid pmbus_core $(SPLIT)
# Linux's own unit tests (drivers/iio/test, lib), unmodified: each its own program against the
# shim, linked without the shim's main. A KUnit test's main() is kunit/test.h's; a lib self-test's
# is its module_init (FERRY_SELFTEST). Run on QNX by tools/kunit.py
KUNIT   := iio-test-format test_bits
SELFTEST := test-kstrtox
DRIVERS := $(filter-out $(bmp280-objs) $(LIBS) $(KUNIT),$(notdir $(basename $(wildcard $(LINUX)/*/*.c $(LINUX)/*/*/*.c)))) bmp280
vpath %.c $(sort $(dir $(wildcard $(LINUX)/*/*.c $(LINUX)/*/*/*.c))) ../third_party/linux/lib

all: $(DRIVERS:%=$(OUT)/ferry-%) $(OUT)/ferry-tsl2563-v6.8 $(KUNIT:%=$(OUT)/ferry-kunit-%) $(SELFTEST:%=$(OUT)/ferry-selftest-%)

$(OUT)/shim/%.o: src/%.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/shim
	$(QCC) $(CFLAGS) -c -o $@ $<

$(OUT)/drv/%.o: %.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/drv
	$(QCC) $(CFLAGS) -DKBUILD_MODNAME='"$*"' -c -o $@ $<

# the PMBus core with debugfs, as the reference kernel has it: its debugfs setup probes the chip
$(OUT)/drv/pmbus_core.o: CFLAGS += -DCONFIG_DEBUG_FS=1

$(OUT)/libferry-linux.a: $(LIBS:%=$(OUT)/drv/%.o)
	rm -f $@ && nto$(ARCH:%le=%)-ar rcs $@ $^

$(OUT)/ferry-%: $(OUT)/drv/%.o $(SHIM) $(OUT)/libferry-linux.a
	$(QCC) -o $@ $^ -lubsan

$(OUT)/ferry-bmp280: $(bmp280-objs:%=$(OUT)/drv/%.o) $(SHIM) $(OUT)/libferry-linux.a
	$(QCC) -o $@ $^ -lubsan

$(OUT)/ferry-kunit-%: $(OUT)/drv/%.o $(filter-out $(OUT)/shim/main.o,$(SHIM)) $(OUT)/libferry-linux.a
	$(QCC) -o $@ $^ -lubsan

$(OUT)/ferry-selftest-%: $(OUT)/drv/%.o $(filter-out $(OUT)/shim/main.o,$(SHIM)) $(OUT)/libferry-linux.a
	$(QCC) -o $@ $^ -lubsan

$(SELFTEST:%=$(OUT)/drv/%.o): CFLAGS += -DFERRY_SELFTEST

# the IIO core as v6.8 shipped it, without the backported fix: the fault-isolation demo's real bug
$(OUT)/shim-v6.8/iio.o: src/iio.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/shim-v6.8
	$(QCC) $(CFLAGS) -DFERRY_V68_AS_RELEASED -c -o $@ $<

$(OUT)/ferry-%-v6.8: $(OUT)/drv/%.o $(filter-out $(OUT)/shim/iio.o,$(SHIM)) $(OUT)/shim-v6.8/iio.o $(OUT)/libferry-linux.a
	$(QCC) -o $@ $^ -lubsan

$(OUT)/shim $(OUT)/drv $(OUT)/shim-v6.8:
	mkdir -p $@

clean:
	rm -rf build

.PHONY: all clean
.SECONDARY:
