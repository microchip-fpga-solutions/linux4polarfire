// SPDX-License-Identifier: GPL-2.0
/**
 * Microchip GPON driver
 *
 * Copyright (C) 2026 Microchip Technology Inc. and its subsidiaries.
 *
 * Author: svc-fpga-sol <svc-fpga-sol@microchip.com>
 *
 */

#ifndef _MICROCHIP_GPONOLTMAC_CMDS_H_
#define _MICROCHIP_GPONOLTMAC_CMDS_H_

#include <linux/types.h>

#define MAX_GPON_CONFIG_SIZE	4096
#define GPON_CMD_ERR_STR_LEN	128

struct mchp_gpon_config_cmd_resp {
	__u8  cmd;
	__u8  cmd_status;
	__be64 gpon_dev_id;
	__be16 gpon_config_size;
	__u8  cmd_status_string_avail;
	__u8  cmd_status_string[GPON_CMD_ERR_STR_LEN];
	__u8  reserved[3];	/* pad: keeps gpon_config_data 4-byte aligned (offset 144) */
	__u8  gpon_config_data[];
} __packed;

#define MCHP_GPON_CONFIG_CMD	_IOWR('G', 1, struct mchp_gpon_config_cmd_resp)

enum MCHP_GPON_CONFIG_CMDS {
	MCHP_GPON_GET_PARAM = 1,
	MCHP_GPON_SET_PARAM,
	MCHP_GPON_SN_REQ,
	MCHP_GPON_RANGING_REQ,
	MCHP_GPON_GET_RANGING_XMIT_TS,
	MCHP_GPON_XMIT_PLOAM,
	MCHP_GPON_RECV_PLOAM,
	MCHP_GPON_XMIT_OMCI,
	MCHP_GPON_RECV_OMCI,
	MCHP_GPON_RECV_OMCI_CONFIG,
	MCHP_GPON_RECV_ALLOC_ID_CONFIG,
	MCHP_GPON_GET_STATISTICS,
	MCHP_GPON_GET_DBRU,
	MCHP_GPON_DBA_START_STOP,
	MCHP_GPON_SET_DBA_BW,
	MCHP_GPON_EVENTFD,
	MCHP_GPON_RECV_PLOAM_BATCH,
	MCHP_GPON_RECV_OMCI_BATCH,
	MCHP_GPON_RECV_DBRU_BATCH,
	MCHP_GPON_GET_VERSION,
};

#define PLOAM_MSG_SIZE		12
#define PLOAM_MSG_TS_SIZE	(8)

#define OMCI_MSG_SIZE		48

enum MCHP_GPON_PARAM_TYPES {
	MCHP_GPON_PARAM_UOH = 1,
	MCHP_GPON_PARAM_EBL,
};

struct mchp_gpon_uoh_params {
	__u8 bcast_onu_id; /**< Broadcast ONU ID. Default value: 0xff */
	__u8 msg_id; /**< Message ID : 0x01 */
	__u8 guard_bits; /**< Guard bits. */
	__u8 type1_pbits; /**< Type 1 preamble bits. */
	__u8 type2_pbits; /**< Type 2 preamble bits. */
	__u8 type3_pbits; /**< Type 3 preamble bits. */
	__u8 delim_byte1; /**< Delimiter byte 1. */
	__u8 delim_byte2; /**< Delimiter byte 2. */
	__u8 delim_byte3; /**< Delimiter byte 3. */
	/** e: Pre eq delay, m: SN Mask , ss: extra SN response,  pp : Power Mode . */
	__u8 xxemsspp;
	__u8 preassigned_delay_msb; /**< Most significant byte of preassigned delay. */
	__u8 preassigned_delay_lsb; /**< Least significant byte of preassigned delay. */
} __packed;

struct mchp_gpon_ebl_params {
	__u8 bcast_onu_id; /**< Broadcast ONU ID. Default value: 0xff */
	__u8 msg_id; /**< Message ID: 0x14 */
	__u8 type3_pbytes_prs; /**< Preranged state (03-04) */
	__u8 type3_pbytes_rs; /**< Ranged state (05-06) */
	__u8 ebl_zeros[8]; /**< Zero fill as per specification */
} __packed;

struct mchp_gpon_param {
	__u16 param_type;
	__u8 param_data[];
};

struct mchp_gpon_ploam_xmit {
	__u8 msg[PLOAM_MSG_SIZE];
} __packed;

struct mchp_gpon_ploam_recv {
	__u8 msg_valid;
	__u8 msg[PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE];
} __packed;

struct mchp_gpon_ranging_request {
	__u8 onu_id;
} __packed;

struct mchp_gpon_dba_start_stop {
	__u16 start_stop;
	__u16 dba_cycle_len;
} __packed;

struct mchp_gpon_dba_alloc_id_bw {
	__u8 onu_id;
	__u16 allocid;
	__u32 alloc_bytes;
	__u16 count; /* How many times to allocate */
	__u16 num_si; /* How Frequent to allocate, once per num_si  */
	__u8 dbru_info; /* 00 - No DBRU,  01 - Mode 0 DBRU, 10 - Mode 1 DBRU */
};

struct mchp_gpon_dba_bw {
	__u16 dba_cycle_len;
	__u16 num_alloc_ids;
	struct mchp_gpon_dba_alloc_id_bw aidbw[] __aligned(8);
} __packed;

struct mchp_gpon_ranging_xmit_ts {
	__u8 onu_id;
	__u32 sfc;
	__u32 bits;
	__u32 bytes_count;
	__u32 rx_sfc;
	__u32 rx_bits;
} __packed;

struct mchp_gpon_omci_xmit {
	__u16 gem_id;
	__u16 reserved;		/* pad: keeps msg 4-byte aligned */
	__u8 msg[OMCI_MSG_SIZE];
} __packed;

struct mchp_gpon_omci_recv_config {
	__u16 enable; /* Enable or disable receiving */
	__u16 alloc_id;
	__u16 gem_id; /* GEM ID */
} __packed;

struct mchp_gpon_alloc_id_recv_config {
	__u16 enable; /* Enable or disable receiving */
	__u16 alloc_id;
} __packed;

struct mchp_gpon_omci_recv {
	__u8 msg_valid;
	__u16 gem_id; /* GEM ID */
	__u8 msg[OMCI_MSG_SIZE];
} __packed;

struct mchp_gpon_ploam_recv_batch {
	__u16 max_bytes;	/* in: bytes available in msg[] */
	__u16 num_msgs;		/* out: entries stored in msg[] */
	struct mchp_gpon_ploam_recv msg[];
} __packed;

struct mchp_gpon_omci_recv_batch {
	__u16 max_bytes;	/* in: bytes available in msg[] */
	__u16 num_msgs;		/* out: entries stored in msg[] */
	struct mchp_gpon_omci_recv msg[];
} __packed;

#define PLOAM_RX_MSG_LEN	(PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE)
#define PLOAM_RX_BATCH_MAX	\
	((MAX_GPON_CONFIG_SIZE - sizeof(struct mchp_gpon_ploam_recv_batch)) / \
	 sizeof(struct mchp_gpon_ploam_recv))
#define OMCI_RX_BATCH_MAX	\
	((MAX_GPON_CONFIG_SIZE - sizeof(struct mchp_gpon_omci_recv_batch)) / \
	 sizeof(struct mchp_gpon_omci_recv))

/* One DBRU value read from hardware for an alloc-ID in a DBA cycle. */
struct mchp_gpon_dbru_entry {
	__u16 alloc_id;
	__u32 dbru_val;
} __packed;

/* Batch read of queued DBRU entries. max_bytes: in, bytes available in entry[];
 * num_entries: out, entries stored in entry[].
 */
struct mchp_gpon_dbru_recv_batch {
	__u16 max_bytes;
	__u16 num_entries;
	struct mchp_gpon_dbru_entry entry[];
} __packed;

#define DBRU_BATCH_MAX	((MAX_GPON_CONFIG_SIZE - sizeof(struct mchp_gpon_dbru_recv_batch)) / \
			sizeof(struct mchp_gpon_dbru_entry))

struct mchp_gpon_eventfd {
	__u8 gp; /* Get =1, Put = 0 */
	__s32 efd;
} __packed;

/*
 * DBA shared state. The kernel driver and the userspace libraries both use
 * these definitions; the DBA buffer is mapped from the driver into userspace,
 * so there must be exactly one definition (no per-side copies).
 */
/* Reply size for MCHP_GPON_GET_VERSION (version string, NUL terminated). */
#define MCHP_GPON_VERSION_LEN		64

#define NUM_ALLOC_ID			4096    /* number of alloc IDs (12 bits) */
#define MAX_ALLOC_ID			4095    /* largest valid alloc ID */
#define DBAC_FIFO_LEN			16
#define DBAC_MAX_NUM_ALLOC_ID		512
#define U32_NUM_BITS			32
#define DBAC_MAX_NUM_ALLOC_ID_U32	(DBAC_MAX_NUM_ALLOC_ID / U32_NUM_BITS)

struct mchp_gpon_dba_alloc_id_allocation {
	__u8 onu_id;
	__u8 dbru_info; /* 00 - No DBRU,  01 - Mode 0 DBRU, 10 - Mode 1 DBRU */
	__u16 alloc_id;
	__u16 alloc_bytes;
} __packed;

/* Layout is fixed: daid_bitmap at offset 8 and dca[] at offset 16 keep every
 * u32 word 4-byte aligned. The padding fields and the aligned(4) attributes
 * must stay together. The struct is shared with the kernel driver.
 */
struct mchp_gpon_dba_cycle_allocation {
	__u64 priv; /* back-pointer stored as fixed-size integer for 32/64-bit compat */
	/* From DBAC_MAX_NUM_ALLOC_ID, which are to be used for allocation (offset 8) */
	__u32 daid_bitmap[DBAC_MAX_NUM_ALLOC_ID_U32] __attribute__((aligned(4)));
	/* Serial Number Req : 1 Ranging Req : 2 (cleared to 0 by driver after only once) */
	__u8   sn_rang_req;
	__u8   rang_onu_id; /* onu id for ranging req */
	__u16 num; /* Number of dba cycles to use this same allocations */
	__u16 dba_cycle_len; /* Number of GPON cycles for this DBA allocation */
	struct mchp_gpon_dba_alloc_id_allocation daid[DBAC_MAX_NUM_ALLOC_ID];
	__u16 pad; /* keeps sizeof a multiple of 4 */
} __packed;

struct mchp_gpon_dba_allocation {
	__u64 priv; /* back-pointer stored as fixed-size integer for 32/64-bit compat */
	__u16 dba_run; /* 0: stop 1: Resume */
	__u16 dca_pi; /* dca producer index, updated by DBA algorithm */
	__u16 dca_ci; /* dca consume index, updated by Interrupt handler */
	__u16 pad; /* aligns dca[] to offset 16 */
	struct mchp_gpon_dba_cycle_allocation dca[DBAC_FIFO_LEN] __attribute__((aligned(4)));
} __packed;

struct mchp_gpon_dev_statistics {
	__u32 ploam_rx_count;
	__u32 ploam_crc_errors;
	__u32 omci_rx_count;
	__u32 omci_crc_errors;
};

#endif /* _MICROCHIP_GPONOLTMAC_CMDS_H_ */
