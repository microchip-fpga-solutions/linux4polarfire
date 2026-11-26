/* SPDX-License-Identifier: GPL-2.0 */
/**
 * Microchip GPON backend interface (ops) abstraction
 *
 * Copyright (C) 2026 Microchip Technology Inc. and its subsidiaries.
 *
 * The GPON driver is backed by the memory-mapped AXI interface.  A
 * concrete backend fills in a `struct mchp_gpon_ops` and the top-level
 * driver dispatches all hardware accesses through this table (patterned
 * after Intel ixgbe's hw->mac.ops).
 *
 * The backend is chosen at probe time from the device tree property
 * "gpon_interface":
 *     "axi"      -> mchp_gponoltmac_axi_ops       (default when property absent)
 */

#ifndef __MICROCHIP_GPONOLTMAC_OPS_H__
#define __MICROCHIP_GPONOLTMAC_OPS_H__

#include <linux/types.h>

struct mchp_gpon_dev;
struct mchp_gpon_dba_bw;

/**
 * struct mchp_gpon_ops - GPON backend operations
 *
 * Function pointers correspond one-to-one with the hardware-facing
 * operations that the core driver (microchip-gponoltmac.c) needs to invoke.
 * A NULL pointer is only permitted if the caller specifically checks
 * for it.
 */
struct mchp_gpon_ops {
	const char *name;

	/* Bring-up / teardown */
	void (*device_init)(struct mchp_gpon_dev *gpon_dev);

	/* PLOAM path */
	int  (*ploam_xmit)(struct mchp_gpon_dev *gpon_dev, u8 *ploam_msg);
	int  (*recv_ploam_msg)(struct mchp_gpon_dev *gpon_dev, u8 *rx_ploam_msg);
	void (*enable_ploam_intr)(struct mchp_gpon_dev *gpon_dev);
	void (*disable_ploam_intr)(struct mchp_gpon_dev *gpon_dev);
	int  (*get_ploam_status)(struct mchp_gpon_dev *gpon_dev);

	/* OMCI path */
	int  (*omci_xmit)(struct mchp_gpon_dev *gpon_dev, u16 gem_id, u8 *omci_msg);
	int  (*recv_omci_msg)(struct mchp_gpon_dev *gpon_dev, u16 *gem_id, u8 *rx_omci_msg);
	int  (*omci_recv_config)(struct mchp_gpon_dev *gpon_dev, u16 alloc_id, u16 gem_id,
				 u16 enable);
	int  (*alloc_id_recv_enable)(struct mchp_gpon_dev *gpon_dev, u16 alloc_id, u16 enable);
	void (*enable_omci_intr)(struct mchp_gpon_dev *gpon_dev);
	void (*disable_omci_intr)(struct mchp_gpon_dev *gpon_dev);
	int  (*get_omci_status)(struct mchp_gpon_dev *gpon_dev);

	/* DBA */
	void (*dba_start)(struct mchp_gpon_dev *gpon_dev, __u16 dba_cycle_len);
	void (*dba_stop)(struct mchp_gpon_dev *gpon_dev);
	void (*dba_set_single)(struct mchp_gpon_dev *gpon_dev, __u16 onu_id,
			       __u16 alloc_id, __u16 alloc_bytes, __u8 dbru_info);
	uint32_t (*dba_get_dbru_info)(struct mchp_gpon_dev *gpon_dev, __u16 alloc_id);
	void (*enable_dba_intr)(struct mchp_gpon_dev *gpon_dev);
	void (*disable_dba_intr)(struct mchp_gpon_dev *gpon_dev);
	int  (*get_dba_status)(struct mchp_gpon_dev *gpon_dev);

	/* Ranging / SN */
	void (*sn_request)(struct mchp_gpon_dev *gpon_dev);
	void (*ranging_request)(struct mchp_gpon_dev *gpon_dev, u8 onu_id);
	void (*get_ranging_tx_ts)(struct mchp_gpon_dev *gpon_dev, u8 onu_id, u32 *sfc, u32 *bits,
				  u32 *bytes_count);
	void (*get_ranging_rx_ts)(struct mchp_gpon_dev *gpon_dev, u8 onu_id, u32 *sfc, u32 *bits);
};

/* Backend instances */
extern const struct mchp_gpon_ops mchp_gponoltmac_axi_ops;

#endif /* __MICROCHIP_GPONOLTMAC_OPS_H__ */
