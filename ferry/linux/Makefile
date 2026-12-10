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
DRIVERS := $(wildcard ../third_party/linux/drivers/*/*.c ../third_party/linux/drivers/*/*/*.c)

all: ferry_i2c drivers $(BUILD)/ferry-cat

$(BUILD)/ferry-cat: ../tools/ferry-cat.c
	mkdir -p $(BUILD)
	$(CC) -O2 -Wall -o $@ $<

drivers:
	mkdir -p $(BUILD)/drivers
	cp $(DRIVERS) $(wildcard ../third_party/linux/drivers/*/*.h) $(BUILD)/drivers/
	echo 'obj-m := $(notdir $(DRIVERS:.c=.o))' > $(BUILD)/drivers/Makefile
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
