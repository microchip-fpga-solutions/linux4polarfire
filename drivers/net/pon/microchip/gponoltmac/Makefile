# SPDX-License-Identifier: GPL-2.0
#
# Makefile for the Microchip GPONOLTMAC driver.
#

#
# For in kernel tree variables
#
obj-$(CONFIG_MICROCHIP_GPONOLTMAC) += mchp_gponoltmac.o

mchp_gponoltmac-objs := microchip-gponoltmac.o microchip-gponoltmac-axi.o

#
# For out of kernel tree builds
#
ifneq ($(KERNELRELEASE),)
# Called from kernel build system
else

CONFIG_MICROCHIP_GPONOLTMAC ?= m

ifdef KERNEL_SRC
  KERNEL_SRC_DIR := $(KERNEL_SRC)
else
  KERNEL_SRC_DIR ?= /lib/modules/$(shell uname -r)/build
endif

all:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) CONFIG_MICROCHIP_GPONOLTMAC=$(CONFIG_MICROCHIP_GPONOLTMAC) modules

modules_install:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) CONFIG_MICROCHIP_GPONOLTMAC=$(CONFIG_MICROCHIP_GPONOLTMAC) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC_DIR) M=$(CURDIR) clean

endif
