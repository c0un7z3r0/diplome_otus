ifneq ($(KERNELRELEASE),)
obj-m += mem3x100_device.o
mem3x100_device-y := src/mem3x100_device.o
ccflags-y += -I$(src)/inc
else
KDIR ?= /lib/modules/$(shell uname -r)/build
ROOT := $(CURDIR)
BUILD_DIR := $(ROOT)/build
LEGACY_DIR := $(BUILD_DIR)/legacy
# Query the target headers, not the running kernel (KDIR may be overridden).
KBUILD_VERSION = $(shell $(MAKE) -s --no-print-directory -C "$(KDIR)" kernelversion)
# Override with KBUILD_MO=0 or 1 for vendor kernels with backported features.
KBUILD_MO ?= $(shell printf '%s\n' '$(KBUILD_VERSION)' | awk -F. 'NF >= 2 && $$1 ~ /^[0-9]+$$/ && $$2 ~ /^[0-9]+$$/ { print ($$1 > 6 || ($$1 == 6 && $$2 >= 13)) ? 1 : 0 }')
PROTECT_MBR ?= 1
.PHONY: all module load unload clean test check
all: module test
module:
	@mkdir -p "$(BUILD_DIR)"
	@case "$(KBUILD_MO)" in 0|1) ;; *) echo "Cannot determine Kbuild version; set KBUILD_MO=0 or 1" >&2; exit 1;; esac
	@if [ "$(KBUILD_MO)" = 1 ]; then \
		$(MAKE) -C "$(KDIR)" M="$(ROOT)" MO="$(BUILD_DIR)" modules; \
	else \
		mkdir -p "$(LEGACY_DIR)/src" "$(LEGACY_DIR)/inc" && \
		cp Makefile "$(LEGACY_DIR)/Makefile" && \
		cp src/*.c "$(LEGACY_DIR)/src/" && \
		cp inc/*.h "$(LEGACY_DIR)/inc/" && \
		$(MAKE) -C "$(KDIR)" M="$(LEGACY_DIR)" modules && \
		cp "$(LEGACY_DIR)/mem3x100_device.ko" "$(BUILD_DIR)/mem3x100_device.ko"; \
	fi
test: build/test_device build/test_mbr

build/test_device: test/test_device.c inc/mem3x100_device.h inc/mem3x100_device_ioctl.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -Iinc -o $@ $<

build/test_mbr: test/test_mbr.c inc/mem3x100_device.h inc/mem3x100_device_ioctl.h
	@mkdir -p build
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -Iinc -o $@ $<

check: test
	sudo ./build/test_device
	sudo ./build/test_mbr

load: module
	sudo insmod "$(BUILD_DIR)/mem3x100_device.ko" protect_mbr=$(PROTECT_MBR)
unload:
	sudo rmmod mem3x100_device
clean:
	rm -rf "$(BUILD_DIR)"
endif
