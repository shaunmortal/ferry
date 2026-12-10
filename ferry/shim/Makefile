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
CFLAGS  := $(KFLAGS) -O2 -g -std=gnu11 -Wall -Wno-unused-function -Wno-pointer-sign -Wno-unused-const-variable -Werror=implicit-function-declaration -Iinclude
SHIM    := $(patsubst src/%.c,$(OUT)/shim/%.o,$(wildcard src/*.c))
DRIVERS := $(notdir $(basename $(wildcard $(LINUX)/*/*.c $(LINUX)/*/*/*.c)))
vpath %.c $(sort $(dir $(wildcard $(LINUX)/*/*.c $(LINUX)/*/*/*.c)))

all: $(DRIVERS:%=$(OUT)/ferry-%) $(OUT)/ferry-tsl2563-v6.8

$(OUT)/shim/%.o: src/%.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/shim
	$(QCC) $(CFLAGS) -c -o $@ $<

$(OUT)/drv/%.o: %.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/drv
	$(QCC) $(CFLAGS) -DKBUILD_MODNAME='"$*"' -c -o $@ $<

$(OUT)/ferry-%: $(OUT)/drv/%.o $(SHIM)
	$(QCC) -o $@ $^ -lubsan

# the IIO core as v6.8 shipped it, without the backported fix: the fault-isolation demo's real bug
$(OUT)/shim-v6.8/iio.o: src/iio.c $(wildcard include/ferry/*.h) Makefile | $(OUT)/shim-v6.8
	$(QCC) $(CFLAGS) -DFERRY_V68_AS_RELEASED -c -o $@ $<

$(OUT)/ferry-%-v6.8: $(OUT)/drv/%.o $(filter-out $(OUT)/shim/iio.o,$(SHIM)) $(OUT)/shim-v6.8/iio.o
	$(QCC) -o $@ $^ -lubsan

$(OUT)/shim $(OUT)/drv $(OUT)/shim-v6.8:
	mkdir -p $@

clean:
	rm -rf build

.PHONY: all clean
.SECONDARY:
