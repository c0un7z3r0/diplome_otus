ifneq ($(KERNELRELEASE),)
obj-m += mem100_device.o
mem100_device-y := src/mem100_device.o
ccflags-y += -I$(src)/inc
else
KDIR ?= /lib/modules/$(shell uname -r)/build
ROOT := $(CURDIR)
.PHONY: all module load unload clean test check
all: module test
module:
	$(MAKE) -C $(KDIR) M=$(ROOT) modules
test: build/test_device build/test_mbr

build/test_device: test/test_device.c inc/mem100_device.h inc/mem100_device_ioctl.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -Iinc -o $@ $<

build/test_mbr: test/test_mbr.c inc/mem100_device.h inc/mem100_device_ioctl.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -Iinc -o $@ $<

check: test
	sudo ./build/test_device
	sudo ./build/test_mbr

load: module
	sudo insmod $(ROOT)/mem100_device.ko
unload:
	sudo rmmod mem100_device
clean:
	$(MAKE) -C $(KDIR) M=$(ROOT) clean
	rm -rf build
endif
