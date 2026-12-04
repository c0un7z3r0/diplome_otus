ifneq ($(KERNELRELEASE),)
obj-m += mem100_device.o
mem100_device-y := src/mem100_device.o
ccflags-y += -I$(src)/inc
else
KDIR ?= /lib/modules/$(shell uname -r)/build
ROOT := $(CURDIR)
.PHONY: all module load unload clean
all: module
module:
	$(MAKE) -C $(KDIR) M=$(ROOT) modules
load: module
	sudo insmod $(ROOT)/mem100_device.ko
unload:
	sudo rmmod mem100_device
clean:
	$(MAKE) -C $(KDIR) M=$(ROOT) clean
endif
