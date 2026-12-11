# SPDX-License-Identifier: GPL-2.0
# Builds build/ferry_i2c.ko from ferry_i2c.c and the shared ../chip/fchip.[ch], and
# build/drivers/<driver>.ko from the very ../third_party/linux driver sources the QNX
# side compiles, so the judge compares one source on two systems (the distro's own
# modules carry later backports).
# The sources are copied into build/ (ferry_i2c.c as ferry_i2c_main.c, since a
# multi-object module can't share its name with one of its sources); kbuild then
# reads this same Makefile there, with KERNELRELEASE set.
ifneq ($(KERNELRELEASE),)
obj-m := ferry_i2c.o
ferry_i2c-objs := ferry_i2c_main.o fchip.o
else
KDIR ?= /lib/modules/$(shell uname -r)/build
BUILD ?= $(CURDIR)/build
# drivers/iio/test: Linux's KUnit tests for the IIO core, which tools/kunit.py runs on QNX only
DRIVERS := $(filter-out ../third_party/linux/drivers/iio/test/%,$(wildcard ../third_party/linux/drivers/*/*.c ../third_party/linux/drivers/*/*/*.c))
# a driver built from several files becomes one module named for it, as on QNX (Kbuild itself
# makes bmp280 two: bmp280.ko, core and regmap, and bmp280-i2c.ko)
BMP280_OBJS := bmp280-core.o bmp280-regmap.o bmp280-i2c.o
# the PMBus drivers' regulator options, which the reference kernel builds in, are off here as on
# QNX, which has no regulator framework (registering a regulator reads the chip)
REGULATOR_OFF := $(sort $(shell grep -ho 'CONFIG_SENSORS_[A-Z0-9_]*_REGULATOR' $(DRIVERS)))

all: ferry_i2c drivers $(BUILD)/ferry-cat $(BUILD)/ferry-sensors

$(BUILD)/ferry-cat $(BUILD)/ferry-sensors: $(BUILD)/%: ../tools/%.c
	mkdir -p $(BUILD)
	$(CC) -O2 -Wall -Wextra -Werror -o $@ $<

drivers:
	mkdir -p $(BUILD)/drivers
	cp $(DRIVERS) $(wildcard ../third_party/linux/drivers/*/*.h ../third_party/linux/drivers/*/*/*.h) $(BUILD)/drivers/
	echo 'obj-m := $(filter-out $(BMP280_OBJS),$(notdir $(DRIVERS:.c=.o))) bmp280.o' > $(BUILD)/drivers/Makefile
	echo 'bmp280-objs := $(BMP280_OBJS)' >> $(BUILD)/drivers/Makefile
	printf '#undef %s\n' $(REGULATOR_OFF) > $(BUILD)/drivers/ferry-config.h
	echo 'ccflags-y := -include $$(src)/ferry-config.h' >> $(BUILD)/drivers/Makefile
	$(MAKE) -C $(KDIR) M=$(BUILD)/drivers modules

ferry_i2c:
	mkdir -p $(BUILD)
	cp Makefile $(BUILD)/Makefile
	cp ferry_i2c.c $(BUILD)/ferry_i2c_main.c
	cp ../chip/fchip.c ../chip/fchip.h $(BUILD)/
	$(MAKE) -C $(KDIR) M=$(BUILD) modules

.PHONY: all drivers ferry_i2c clean

clean:
	rm -rf $(BUILD)
endif
