/* SPDX-License-Identifier: (GPL-2.0) */
/**
 * Microchip GPON driver
 *
 * Copyright (C) 2025 Microchip Technology Inc. and its subsidiaries
 *
 * Author: Pallela Venkat Karthik <pallela.karthik@microchip.com>
 *
 */

#ifndef __MICROCHIP_GPON_H__
#define __MICROCHIP_GPON_H__

#include <linux/module.h>
#include <linux/io.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/cdev.h>
#include <linux/bitfield.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/interrupt.h>
#include <linux/eventfd.h>
#include <linux/bitmap.h>
#include <linux/gfp.h>
#include <linux/mm.h>
#include <asm/barrier.h>

#include <linux/spinlock.h>
#include "microchip-gpon-ops.h"
#include "microchip-gpon-cmds.h"

#include <linux/kconfig.h>
#include <linux/printk.h>
#include <linux/device.h>

/*
 * Trace messages.  The driver's pr_debug() and dev_dbg() calls are kept as
 * they are.  When the kernel has CONFIG_DYNAMIC_DEBUG, they stay the kernel's
 * dynamic-debug call sites, controlled at runtime through
 * /sys/kernel/debug/dynamic_debug/control.  When it does not, they are
 * redefined here to print unconditionally, so the trace is visible on a
 * kernel built without dynamic debug.
 */
#if !IS_ENABLED(CONFIG_DYNAMIC_DEBUG)
#undef pr_debug
#define pr_debug(fmt, ...)	pr_info(fmt, ##__VA_ARGS__)
#undef dev_dbg
#define dev_dbg(dev, fmt, ...)	dev_info(dev, fmt, ##__VA_ARGS__)
#endif

/* GPON device, driver strings */
#define MCHP_GPON_PDEV_DRV_NAME		"microchip-gpon"
#define MCHP_GPON_CHARDEV_NAME		"mchpcgpon"
#define MCHP_GPON_CHARDEV_CLASS_NAME	"mchpgpon-class"
#define MCHP_GPON_NUM_CHARDEVS		1

#define PLOAM_MSG_SIZE			12
#define PLOAM_MSG_TS_SIZE (8)
#define OMCI_MSG_SIZE			48
#define MAX_DBA_ALLOC_ID_COUNT		256

#define MCHP_GPON_PRIV_SIZE 4096
#define DBRU 1

enum {
	MSG_PLOAM = 0x1,
	MSG_OMCI = 0x2
}; /*GPON_MSG_TYPE*/

struct ploam_msg {
	u8 msg[PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE];
};

struct ploam_fifo {
	struct mutex m;	/* protects head, tail and count */
	u16 num_elements;
	u16 count;
	u16 head;
	u16 tail;
	struct ploam_msg msg[];
};

struct omci_msg {
	u16 gem_id;
	u8 msg[OMCI_MSG_SIZE];
};

struct omci_fifo {
	struct mutex m;	/* protects head, tail and count */
	u16 num_elements;
	u16 count;
	u16 head;
	u16 tail;
	struct omci_msg msg[];
};

/**
 * struct mchp_gpon_dev - private per device data
 * @pdev:		Pointer to platform device
 * @classdev:		Pointer to class device
 * @cdevname:		Name of character device
 * @cdev:		Character device
 * @class:		Pointer to class
 * @dev:		Device
 * @gpon_dev_mutex:		Mutex to lock multiple configurations at a time
 * @gpon_reg_base:	IO Mapped base address
 * @gpon_dev_id:		GPON device id
 * @core_clk_rate:	Operating clock rate of GPON Device
 * @qbv_gcl_mul:	Multiplier for Qbv scheduler time fields
 * @qbv_gcl_div:	Divider for Qbv scheduler time fields
 * @gpon_config_buff:	Buffer which holds command and response
 */
/* DBRU values read in the DBA interrupt, drained in batches by the
 * MCHP_GPON_RECV_DBRU_BATCH ioctl. Fixed-size ring; when full, new entries
 * are dropped and counted in 'dropped'.
 */
#define DBRU_QUEUE_LEN 1024

struct dbru_queue {
	struct mchp_gpon_dbru_entry e[DBRU_QUEUE_LEN];
	unsigned int head;	/* next entry to read */
	unsigned int tail;	/* next free slot */
	unsigned int count;
	u64 dropped;
	spinlock_t lock;	/* DBA interrupt (push) and ioctl (pop) */
};

struct mchp_gpon_dev {
	struct platform_device *pdev;
	struct device *classdev;
	char cdevname[32];
	struct cdev cdev;
	struct class *class;
	dev_t dev;
	struct mutex gpon_dev_mutex;	/* serialises config ioctls and eventfd registration */
	void __iomem *gpon_reg_base;
	u64 gpon_dev_id;
	int irq;
	u32 core_clk_rate;
	u32 qbv_gcl_mul;
	u32 qbv_gcl_div;
	struct ploam_fifo *pr;
	struct omci_fifo *omcir;
	struct mutex rx_eventfd_ctx_mutex;	/* protects rx_eventfd_ctx */
	struct eventfd_ctx *rx_eventfd_ctx;
	u32 sn_req;
	u32 ranging_req;
	u8 ranging_onu_id;
	u32 dba_status_0;
	u32 ploam_status_0;
	u32 omci_status_0;
	u32 dba_running;
	struct mchp_gpon_dba_allocation *da;
	struct page *da_page;		/* alloc_pages mode only */
	bool dba_mem_vmalloc;		/* DBA buffer from vmalloc (dba_mem=vmalloc) */
	/* Ping-pong DBRU alloc-ID bitmaps. mchp_gpon_dba_si_set() sets bits in
	 * dbru_bitmap[dbru_fill]; mchp_gpon_dba_dbru_get() reads and clears the
	 * other one. The interrupt handler flips dbru_fill after both.
	 */
	unsigned long dbru_bitmap[2][BITS_TO_LONGS(NUM_ALLOC_ID)];
	unsigned int dbru_fill;
	struct dbru_queue dbru_q;
	struct mchp_gpon_dev_statistics stats;
	const struct mchp_gpon_ops *ops; /* selected backend (axi) */
	/* Cast to struct mchp_gpon_axi_priv (unsigned long bitmaps): 8-byte aligned. */
	u8 priv[MCHP_GPON_PRIV_SIZE] __aligned(8);
	u8 gpon_config_buff[] __aligned(8);
};

#endif /* __MICROCHIP_GPON_H__ */
