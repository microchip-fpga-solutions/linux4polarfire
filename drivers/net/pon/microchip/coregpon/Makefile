# SPDX-License-Identifier: GPL-2.0
#
# Makefile for the Microchip CoreGPON driver.
#

#
# For in kernel tree variables
#
obj-$(CONFIG_MICROCHIP_COREGPON) += mchp_coregpon.o

mchp_coregpon-objs := microchip-gpon.o microchip-gpon-axi.o

#
# For out of kernel tree builds
#
ifneq ($(KERNELRELEASE),)
# Called from kernel build system
else

CONFIG_MICROCHIP_COREGPON ?= m

ifdef KERNEL_SRC
  KERNEL_SRC_DIR := $(KERNEL_SRC)
else
  KERNEL_SRC_DIR ?= /lib/modules/$(shell uname -r)/build
endif

all:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) CONFIG_MICROCHIP_COREGPON=$(CONFIG_MICROCHIP_COREGPON) modules

modules_install:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) CONFIG_MICROCHIP_COREGPON=$(CONFIG_MICROCHIP_COREGPON) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) clean

endif
