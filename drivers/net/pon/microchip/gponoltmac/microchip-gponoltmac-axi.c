// SPDX-License-Identifier: GPL-2.0
/*
 * Microchip GPON AXI Interface driver
 *
 * Copyright (C) 2026 Microchip Technology Inc. and its subsidiaries.
 *
 * Author: svc-fpga-sol <svc-fpga-sol@microchip.com>
 *
 */

#include "microchip-gponoltmac-axi.h"
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/string.h>

/*
 * MEMID mapping is software-only: alloc IDs are tracked in the bitmaps, up
 * to MEMID_SLOTS_DDR slots. The AID2MEMID hardware registers are not used.
 */

static u8 crc8_lookup_table[256] = {
	0x00, 0x07, 0x0e, 0x09, 0x1c, 0x1b, 0x12, 0x15,
	0x38, 0x3f, 0x36, 0x31, 0x24, 0x23, 0x2a, 0x2d,
	0x70, 0x77, 0x7e, 0x79, 0x6c, 0x6b, 0x62, 0x65,
	0x48, 0x4f, 0x46, 0x41, 0x54, 0x53, 0x5a, 0x5d,
	0xe0, 0xe7, 0xee, 0xe9, 0xfc, 0xfb, 0xf2, 0xf5,
	0xd8, 0xdf, 0xd6, 0xd1, 0xc4, 0xc3, 0xca, 0xcd,
	0x90, 0x97, 0x9e, 0x99, 0x8c, 0x8b, 0x82, 0x85,
	0xa8, 0xaf, 0xa6, 0xa1, 0xb4, 0xb3, 0xba, 0xbd,
	0xc7, 0xc0, 0xc9, 0xce, 0xdb, 0xdc, 0xd5, 0xd2,
	0xff, 0xf8, 0xf1, 0xf6, 0xe3, 0xe4, 0xed, 0xea,
	0xb7, 0xb0, 0xb9, 0xbe, 0xab, 0xac, 0xa5, 0xa2,
	0x8f, 0x88, 0x81, 0x86, 0x93, 0x94, 0x9d, 0x9a,
	0x27, 0x20, 0x29, 0x2e, 0x3b, 0x3c, 0x35, 0x32,
	0x1f, 0x18, 0x11, 0x16, 0x03, 0x04, 0x0d, 0x0a,
	0x57, 0x50, 0x59, 0x5e, 0x4b, 0x4c, 0x45, 0x42,
	0x6f, 0x68, 0x61, 0x66, 0x73, 0x74, 0x7d, 0x7a,
	0x89, 0x8e, 0x87, 0x80, 0x95, 0x92, 0x9b, 0x9c,
	0xb1, 0xb6, 0xbf, 0xb8, 0xad, 0xaa, 0xa3, 0xa4,
	0xf9, 0xfe, 0xf7, 0xf0, 0xe5, 0xe2, 0xeb, 0xec,
	0xc1, 0xc6, 0xcf, 0xc8, 0xdd, 0xda, 0xd3, 0xd4,
	0x69, 0x6e, 0x67, 0x60, 0x75, 0x72, 0x7b, 0x7c,
	0x51, 0x56, 0x5f, 0x58, 0x4d, 0x4a, 0x43, 0x44,
	0x19, 0x1e, 0x17, 0x10, 0x05, 0x02, 0x0b, 0x0c,
	0x21, 0x26, 0x2f, 0x28, 0x3d, 0x3a, 0x33, 0x34,
	0x4e, 0x49, 0x40, 0x47, 0x52, 0x55, 0x5c, 0x5b,
	0x76, 0x71, 0x78, 0x7f, 0x6a, 0x6d, 0x64, 0x63,
	0x3e, 0x39, 0x30, 0x37, 0x22, 0x25, 0x2c, 0x2b,
	0x06, 0x01, 0x08, 0x0f, 0x1a, 0x1d, 0x14, 0x13,
	0xae, 0xa9, 0xa0, 0xa7, 0xb2, 0xb5, 0xbc, 0xbb,
	0x96, 0x91, 0x98, 0x9f, 0x8a, 0x8d, 0x84, 0x83,
	0xde, 0xd9, 0xd0, 0xd7, 0xc2, 0xc5, 0xcc, 0xcb,
	0xe6, 0xe1, 0xe8, 0xef, 0xfa, 0xfd, 0xf4, 0xf3

};

static u32 omci_crc32_lookuptable[] = {
	0x00000000, 0x04c11db7, 0x09823b6e, 0x0d4326d9, 0x130476dc, 0x17c56b6b,
	0x1a864db2, 0x1e475005, 0x2608edb8, 0x22c9f00f, 0x2f8ad6d6, 0x2b4bcb61,
	0x350c9b64, 0x31cd86d3, 0x3c8ea00a, 0x384fbdbd, 0x4c11db70, 0x48d0c6c7,
	0x4593e01e, 0x4152fda9, 0x5f15adac, 0x5bd4b01b, 0x569796c2, 0x52568b75,
	0x6a1936c8, 0x6ed82b7f, 0x639b0da6, 0x675a1011, 0x791d4014, 0x7ddc5da3,
	0x709f7b7a, 0x745e66cd, 0x9823b6e0, 0x9ce2ab57, 0x91a18d8e, 0x95609039,
	0x8b27c03c, 0x8fe6dd8b, 0x82a5fb52, 0x8664e6e5, 0xbe2b5b58, 0xbaea46ef,
	0xb7a96036, 0xb3687d81, 0xad2f2d84, 0xa9ee3033, 0xa4ad16ea, 0xa06c0b5d,
	0xd4326d90, 0xd0f37027, 0xddb056fe, 0xd9714b49, 0xc7361b4c, 0xc3f706fb,
	0xceb42022, 0xca753d95, 0xf23a8028, 0xf6fb9d9f, 0xfbb8bb46, 0xff79a6f1,
	0xe13ef6f4, 0xe5ffeb43, 0xe8bccd9a, 0xec7dd02d, 0x34867077, 0x30476dc0,
	0x3d044b19, 0x39c556ae, 0x278206ab, 0x23431b1c, 0x2e003dc5, 0x2ac12072,
	0x128e9dcf, 0x164f8078, 0x1b0ca6a1, 0x1fcdbb16, 0x018aeb13, 0x054bf6a4,
	0x0808d07d, 0x0cc9cdca, 0x7897ab07, 0x7c56b6b0, 0x71159069, 0x75d48dde,
	0x6b93dddb, 0x6f52c06c, 0x6211e6b5, 0x66d0fb02, 0x5e9f46bf, 0x5a5e5b08,
	0x571d7dd1, 0x53dc6066, 0x4d9b3063, 0x495a2dd4, 0x44190b0d, 0x40d816ba,
	0xaca5c697, 0xa864db20, 0xa527fdf9, 0xa1e6e04e, 0xbfa1b04b, 0xbb60adfc,
	0xb6238b25, 0xb2e29692, 0x8aad2b2f, 0x8e6c3698, 0x832f1041, 0x87ee0df6,
	0x99a95df3, 0x9d684044, 0x902b669d, 0x94ea7b2a, 0xe0b41de7, 0xe4750050,
	0xe9362689, 0xedf73b3e, 0xf3b06b3b, 0xf771768c, 0xfa325055, 0xfef34de2,
	0xc6bcf05f, 0xc27dede8, 0xcf3ecb31, 0xcbffd686, 0xd5b88683, 0xd1799b34,
	0xdc3abded, 0xd8fba05a, 0x690ce0ee, 0x6dcdfd59, 0x608edb80, 0x644fc637,
	0x7a089632, 0x7ec98b85, 0x738aad5c, 0x774bb0eb, 0x4f040d56, 0x4bc510e1,
	0x46863638, 0x42472b8f, 0x5c007b8a, 0x58c1663d, 0x558240e4, 0x51435d53,
	0x251d3b9e, 0x21dc2629, 0x2c9f00f0, 0x285e1d47, 0x36194d42, 0x32d850f5,
	0x3f9b762c, 0x3b5a6b9b, 0x0315d626, 0x07d4cb91, 0x0a97ed48, 0x0e56f0ff,
	0x1011a0fa, 0x14d0bd4d, 0x19939b94, 0x1d528623, 0xf12f560e, 0xf5ee4bb9,
	0xf8ad6d60, 0xfc6c70d7, 0xe22b20d2, 0xe6ea3d65, 0xeba91bbc, 0xef68060b,
	0xd727bbb6, 0xd3e6a601, 0xdea580d8, 0xda649d6f, 0xc423cd6a, 0xc0e2d0dd,
	0xcda1f604, 0xc960ebb3, 0xbd3e8d7e, 0xb9ff90c9, 0xb4bcb610, 0xb07daba7,
	0xae3afba2, 0xaafbe615, 0xa7b8c0cc, 0xa379dd7b, 0x9b3660c6, 0x9ff77d71,
	0x92b45ba8, 0x9675461f, 0x8832161a, 0x8cf30bad, 0x81b02d74, 0x857130c3,
	0x5d8a9099, 0x594b8d2e, 0x5408abf7, 0x50c9b640, 0x4e8ee645, 0x4a4ffbf2,
	0x470cdd2b, 0x43cdc09c, 0x7b827d21, 0x7f436096, 0x7200464f, 0x76c15bf8,
	0x68860bfd, 0x6c47164a, 0x61043093, 0x65c52d24, 0x119b4be9, 0x155a565e,
	0x18197087, 0x1cd86d30, 0x029f3d35, 0x065e2082, 0x0b1d065b, 0x0fdc1bec,
	0x3793a651, 0x3352bbe6, 0x3e119d3f, 0x3ad08088, 0x2497d08d, 0x2056cd3a,
	0x2d15ebe3, 0x29d4f654, 0xc5a92679, 0xc1683bce, 0xcc2b1d17, 0xc8ea00a0,
	0xd6ad50a5, 0xd26c4d12, 0xdf2f6bcb, 0xdbee767c, 0xe3a1cbc1, 0xe760d676,
	0xea23f0af, 0xeee2ed18, 0xf0a5bd1d, 0xf464a0aa, 0xf9278673, 0xfde69bc4,
	0x89b8fd09, 0x8d79e0be, 0x803ac667, 0x84fbdbd0, 0x9abc8bd5, 0x9e7d9662,
	0x933eb0bb, 0x97ffad0c, 0xafb010b1, 0xab710d06, 0xa6322bdf, 0xa2f33668,
	0xbcb4666d, 0xb8757bda, 0xb5365d03, 0xb1f740b4
};

u8 calc_crc8(u8 *msg, int msg_size)
{
	int i;
	u8 data = 0;
	u8 crc = 0;

	for (i = 0; i < msg_size; i++) {
		data = (u8)(msg[i] ^ crc);
		crc = (u8)(crc8_lookup_table[data]);
	}

	return crc;
}

// Reference from BZIP2
static uint32_t omci_crc32(u8 *buf, u16 size)
{
	u8 *p = buf;
	u32 crc;

	crc = ~0U;
	while (size--) {
		crc = (crc << 8) ^ (omci_crc32_lookuptable[(crc >> 24) ^ (*p)]);
		p++;
	}
	return ~crc;
}

void mchp_gpon_write_register(struct mchp_gpon_dev *gpon_dev, u32 reg, u32 data, u32 mask)
{
	u32 val = data;

	if (mask != 0xFFFFFFFF) {
		val = readl(gpon_dev->gpon_reg_base + reg);
		val = (~mask & val) | data;
	}

	writel(val, gpon_dev->gpon_reg_base + reg);
}

/* Registers with single field do not require read modify write */
void mchp_gpon_write_register_sf(struct mchp_gpon_dev *gpon_dev, u32 reg, u32 data)
{
	writel(data, gpon_dev->gpon_reg_base + reg);
}

int mchp_gponoltmac_axi_set_delimter(struct mchp_gpon_dev  *gpon_dev, u8 delim_len, u32 delim_pattern)
{
	if (delim_len == 24)
		mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DELIM, 0, MCHP_GPONOLTMAC_AXI_DELIM_LEN_MASK);
	else if (delim_len == 20)
		mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DELIM, 1, MCHP_GPONOLTMAC_AXI_DELIM_LEN_MASK);
	else
		return -EINVAL;

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DELIM, delim_pattern, MCHP_GPONOLTMAC_AXI_DELIM_PATTERN_MASK);
	return 0;
}

int mchp_gponoltmac_axi_ploam_xmit(struct mchp_gpon_dev *gpon_dev, u8 *ploam_msg)
{
	u32 p[3];
	u32 crc;

	if (!ploam_msg) {
		pr_err("ploam xmit: NULL message\n");
		return -EINVAL;
	}

	memcpy(p, ploam_msg, sizeof(p));	/* aligned copy of the 12-byte PLOAM payload */
	crc = calc_crc8(ploam_msg, 12);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN, 0, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA1, cpu_to_be32(p[0]),
			 MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA0, cpu_to_be32(p[1]),
			 MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_SOP_EOP, MCHP_GPONOLTMAC_AXI_VALUE_PLOAMD_ITEM_SOP,
		      MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_SOP_EOP_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN, 1, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN, 0, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN_MASK);

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA1, cpu_to_be32(p[2]),
			 MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA0, cpu_to_be32(crc),
			 MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WDATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_SOP_EOP, MCHP_GPONOLTMAC_AXI_VALUE_PLOAMD_ITEM_EOP,
		      MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_SOP_EOP_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN, 1, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN, 0, MCHP_GPONOLTMAC_AXI_PLOAMD_ITEM_WEN_MASK);

	return 0;
}

void mchp_gponoltmac_axi_device_init(struct mchp_gpon_dev *gpon_dev)
{
	/* Temporary Default settings */

	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OLT_DS_RX_SERDES_STATUS, 0x1, 0xFFFFFFFF);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OLT_DS_TX_SERDES_CFG, 0x0, 0xFFFFFFFF);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OLT_DS_TX_SERDES_CFG, 0x3, 0xFFFFFFFF);
	mchp_gponoltmac_axi_set_delimter(gpon_dev, 24, 0xAB5983);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_ONU_INFO, 0xFF, 0xFFFFFFFF);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_ONU_INFO2, 0x00, 0xFFFFFFFF);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_SN_RNG_RTD_OFFSET, 0x00, 0xFFFFFFFF);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_SDU_LEN, 0x0030, MCHP_GPONOLTMAC_AXI_MIN_SDU_LEN_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_SDU_LEN, 0x05ff, MCHP_GPONOLTMAC_AXI_MAX_SDU_LEN_MASK);

	 /* New settings */
	msleep(100);
	/* Enable Ploam and OMCI interrupt */
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK_MASK);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK_MASK);

	/* Set Burst overhead bytes and DBA scheduler unit idx3 size */
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_MIN_BURST_OH_BYTES, 0x32, 0xFFFFFFFF);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_SCHEDULER_UNIT3_BYTES, 0x2000, 0xFFFFFFFF);
}

static u8 pdh[] = "ploam rx [T ";
static u32 *pdh_u32 = (u32 *)pdh;

static void ploam_msg_ascii_display(u8 *ploam_rx_msg_ascii, u8 *ploam_msg, u32 sfc, u32 bits)
{
	u8 i;
	u8 hn, ln;
	u8 add;
	int shift;
	u8 *print_msg = ploam_rx_msg_ascii;

	*(u32 *)ploam_rx_msg_ascii = pdh_u32[0];
	ploam_rx_msg_ascii += sizeof(u32);
	*(u32 *)ploam_rx_msg_ascii = pdh_u32[1];
	ploam_rx_msg_ascii += sizeof(u32);
	*(u32 *)ploam_rx_msg_ascii = pdh_u32[2];
	ploam_rx_msg_ascii += sizeof(u32);

	shift = 28;
	do {
		hn = (sfc >> shift) & 0x0F;
		add = hn < 0xA ? '0' : ('A' - 0xA);
		*ploam_rx_msg_ascii = hn + add;
		ploam_rx_msg_ascii++;
		shift -= 4;
	} while (shift > -4);

	*ploam_rx_msg_ascii = ' ';
	ploam_rx_msg_ascii++;

	shift = 28;
	do {
		hn = (bits >> shift) & 0x0F;
		add = hn < 0xA ? '0' : ('A' - 0xA);
		*ploam_rx_msg_ascii = hn + add;
		ploam_rx_msg_ascii++;
		shift -= 4;
	} while (shift > -4);

	*ploam_rx_msg_ascii = ']';
	ploam_rx_msg_ascii++;

	*ploam_rx_msg_ascii = ' ';
	ploam_rx_msg_ascii++;

	for (i = 0; i < PLOAM_MSG_SIZE + 1; i++) {
		if (i == PLOAM_MSG_SIZE) {
			*ploam_rx_msg_ascii = '|';
			ploam_rx_msg_ascii++;
			*ploam_rx_msg_ascii = ' ';
			ploam_rx_msg_ascii++;
		}

		hn = *ploam_msg >> 4;
		ln = *ploam_msg & 0x0F;

		add = hn < 0xA ? '0' : ('A' - 0xA);
		*ploam_rx_msg_ascii = hn + add;
		ploam_rx_msg_ascii++;

		add = ln < 0xA ? '0' : ('A' - 0xA);
		*ploam_rx_msg_ascii = ln + add;
		ploam_rx_msg_ascii++;

		*ploam_rx_msg_ascii = ' ';
		ploam_rx_msg_ascii++;

		ploam_msg++;
	}

	*ploam_rx_msg_ascii = '\n';
	ploam_rx_msg_ascii++;
	*ploam_rx_msg_ascii = '\0';

	pr_debug("%s", print_msg);
}

int mchp_gponoltmac_axi_recv_ploam_msg(struct mchp_gpon_dev *gpon_dev, u8 *rx_ploam_msg)
{
	int ploam_status;
	u32 rx_ploam_msg_u32[4];
	u32 ts1, ts2;
	u8 crc;
	u8 crc_failed = 0;
	u8 ploam_rx_msg_ascii[128];

	ploam_status = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_AVAIL,
				     MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_AVAIL_MASK);

	if (!ploam_status)
		return -ENOMSG;

	/* Read kept: the error register is sampled here. */
	(void)mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_ERR, 0xFFFFFFFF);

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	rx_ploam_msg_u32[0] = be32_to_cpu(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA,
							MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK));

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	rx_ploam_msg_u32[1] = be32_to_cpu(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA,
							MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK));

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	rx_ploam_msg_u32[2] = be32_to_cpu(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA,
							MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK));

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	rx_ploam_msg_u32[3] = be32_to_cpu(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA,
							MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK));
	memcpy(rx_ploam_msg, rx_ploam_msg_u32, sizeof(rx_ploam_msg_u32));

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	ts1 = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK);

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 1);
	ts2  = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_MASK);

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_EN, 0);

	ploam_msg_ascii_display(ploam_rx_msg_ascii, rx_ploam_msg, ts2, ts1);

	crc = calc_crc8(rx_ploam_msg, 12);

	if (rx_ploam_msg[12] != crc) {
		crc_failed = 1;
		pr_warn("RX ploam message corrupted calc crc : %02x != %02x\n", crc,
			rx_ploam_msg[12]);
	}

	rx_ploam_msg_u32[3] = ts1;
	rx_ploam_msg_u32[4] = ts2;

	if (crc_failed)
		return -EINVAL;

	return 0;
}

void mchp_gponoltmac_axi_enable_ploam_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK_MASK);
}

void mchp_gponoltmac_axi_disable_ploam_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK, 0x1,
				 MCHP_GPONOLTMAC_AXI_RECV_PLOAM_INTERRUPT_MASK_MASK);
}

int mchp_gponoltmac_axi_get_ploam_status(struct mchp_gpon_dev *gpon_dev)
{
	return  mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_AVAIL,
			       MCHP_GPONOLTMAC_AXI_RECV_PLOAM_DATA_AVAIL_MASK);
}

void mchp_gponoltmac_axi_enable_dba_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK_MASK);
}

void mchp_gponoltmac_axi_disable_dba_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK, 0x1,
				 MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK_MASK);
}

int mchp_gponoltmac_axi_get_dba_status(struct mchp_gpon_dev *gpon_dev)
{
	return mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_STATUS,
			      MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_STATUS_MASK);
}

void mchp_gponoltmac_axi_enable_omci_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK_MASK);
}

void mchp_gponoltmac_axi_disable_omci_intr(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK, 0x1,
				 MCHP_GPONOLTMAC_AXI_OMCI_INTERRUPT_MASK_MASK);
}

int mchp_gponoltmac_axi_get_omci_status(struct mchp_gpon_dev *gpon_dev)
{
	return  mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_AVAIL, MCHP_GPONOLTMAC_AXI_OMCI_RX_AVAIL_MASK);
}

void mchp_gponoltmac_axi_dba_start(struct mchp_gpon_dev *gpon_dev, __u16 dba_cycle_len)
{
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA, dba_cycle_len, MCHP_GPONOLTMAC_AXI_DBA_LENGTH_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA, 0, MCHP_GPONOLTMAC_AXI_DBA_INIT_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA, 1, MCHP_GPONOLTMAC_AXI_DBA_INIT_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA, 0, MCHP_GPONOLTMAC_AXI_DBA_INIT_MASK);

	/* Enable DBA interrupt */
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK, 0x0,
				 MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK_MASK);

	pr_info("DBA started with cycle len : %u\n", dba_cycle_len);
}

void mchp_gponoltmac_axi_dba_stop(struct mchp_gpon_dev *gpon_dev)
{
	/* Disable DBA interrupt */
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK, 0x1,
				 MCHP_GPONOLTMAC_AXI_DBA_INTERRUPT_MASK_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA, 1, MCHP_GPONOLTMAC_AXI_DBA_INIT_MASK);

	pr_info("DBA stopped\n");
}

uint32_t mchp_gponoltmac_axi_dba_get_dbru_info(struct mchp_gpon_dev *gpon_dev, __u16 alloc_id)
{
	u32 dbru_info;

	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBRU_RADDR, alloc_id,
				 MCHP_GPONOLTMAC_AXI_DBRU_RADDR_MASK);
	dbru_info = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_DBRU_DATA, MCHP_GPONOLTMAC_AXI_DBRU_DATA_MASK);

	return dbru_info;
}

void mchp_gponoltmac_axi_dba_set_single(struct mchp_gpon_dev *gpon_dev, __u16 onu_id, __u16 alloc_id,
				  __u16 alloc_bytes, __u8 dbru_info)
{
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_BW_CFG, 3, MCHP_GPONOLTMAC_AXI_DBA_BW_CFG_UNITIDX_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_BW_CFG, onu_id, MCHP_GPONOLTMAC_AXI_DBA_BW_CFG_ONU_ID_MASK);
	mchp_gpon_write_register(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_BW_CFG_BYTES, alloc_bytes,
				 MCHP_GPONOLTMAC_AXI_DBA_BW_CFG_BYTES_MASK);
	if (!dbru_info)
		mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_CFG_ALLOC_ID, alloc_id,
			      MCHP_GPONOLTMAC_AXI_DBA_CFG_ALLOC_ID_MASK);

	/* DBRU */
	if (dbru_info)
		mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_CFG_ALLOC_ID, alloc_id | (dbru_info << 12),
			      MCHP_GPONOLTMAC_AXI_DBA_CFG_ALLOC_ID_AND_DBRU_REQ_MASK);
}

void mchp_gpon_sn_request(struct mchp_gpon_dev *gpon_dev)
{
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_SN_RNG_ONU_ID, 0xFE,
			 MCHP_GPONOLTMAC_AXI_DBA_SN_RNG_ONU_ID_MASK);
}

void mchp_gponoltmac_axi_ranging_request(struct mchp_gpon_dev *gpon_dev, u8 onu_id)
{
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_DBA_SN_RNG_ONU_ID, onu_id,
			 MCHP_GPONOLTMAC_AXI_DBA_SN_RNG_ONU_ID_MASK);
}

void mchp_gponoltmac_axi_get_ranging_tx_ts(struct mchp_gpon_dev *gpon_dev, u8 onu_id, u32 *sfc, u32 *bits,
				     u32 *bytes_count)
{
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_TS, onu_id, MCHP_GPONOLTMAC_AXI_RNG_TS_RADDR_MASK);
	*sfc = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_TS_SFI0, MCHP_GPONOLTMAC_AXI_RNG_TS_SFI0_MASK);
	*bits = 8 * mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_TS_START_TIME,
				   MCHP_GPONOLTMAC_AXI_RNG_TS_START_TIME_MASK);
	*bytes_count = 8 * mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_TS_START_TIME,
					  MCHP_GPONOLTMAC_AXI_RNG_TS_BYTE_COUNT_VALUE_MASK);
	pr_debug("ranging tx onuid : %08x sfc : %08x bits : %08x\n", onu_id, *sfc, *bits);
}

void mchp_gponoltmac_axi_get_ranging_rx_ts(struct mchp_gpon_dev *gpon_dev, u8 onu_id, u32 *sfc, u32 *bits)
{
	*sfc = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_RX_TS_SFI0, MCHP_GPONOLTMAC_AXI_RNG_TS_SFI0_MASK);
	*bits = 8 * mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_RNG_RX_TS_START_TIME,
				   MCHP_GPONOLTMAC_AXI_RNG_TS_START_TIME_MASK);
	pr_debug("ranging rx onuid : %08x sfc : %08x bits : %08x\n", onu_id, *sfc, *bits);
}

int mchp_gponoltmac_axi_omci_xmit_mini(struct mchp_gpon_dev *gpon_dev, u16 gem_id, u8 *omci_msg)
{
	u8 i;
	u32 crc;
	u32 data[OMCI_MSG_SIZE / sizeof(u32)];
	u32 tx_cfg;

	memcpy(data, omci_msg, OMCI_MSG_SIZE);	/* aligned copy of the OMCI payload */

	crc = omci_crc32(omci_msg, OMCI_MSG_SIZE - sizeof(u32));

	data[11] = cpu_to_be32(crc);

	pr_debug("omci crc : %08x\n", crc);

	tx_cfg = gem_id << 16;
	tx_cfg |= (7 << 8);

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, tx_cfg);

	for (i = 0; i < 12; i += 2) {
		if (i == 0)
			mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, tx_cfg | 0x4);
		else if (i == 10)
			mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, tx_cfg);
		else
			mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, tx_cfg | 0x1);

		mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[i]));
		mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[i + 1]));
		mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1);
		mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0);
	}

	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x1);
	mchp_gpon_set_reg(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x0);

	return 0;
}

int mchp_gponoltmac_axi_omci_xmit(struct mchp_gpon_dev *gpon_dev, u16 gem_id, u8 *omci_msg)
{
	u32 crc;
	u32 data[OMCI_MSG_SIZE / sizeof(u32)];

	if (!omci_msg) {
		pr_err("omci xmit: NULL message\n");
		return -EINVAL;
	}
	if (gem_id > MAX_GEM_ID) {
		pr_warn("omci xmit: gem id %u out of range (max %d)\n", gem_id, MAX_GEM_ID);
		return -EINVAL;
	}

	memcpy(data, omci_msg, OMCI_MSG_SIZE);	/* aligned copy of the OMCI payload */

	crc = omci_crc32(omci_msg, OMCI_MSG_SIZE - sizeof(u32));

	data[11] = cpu_to_be32(crc);

	pr_debug("omci crc : %08x\n", crc);

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x0,
			 MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_SOP_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_EOP_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, gem_id, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_XID_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x07, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_MOD_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_SOP_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[0]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[1]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_SOP_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[2]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[3]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[4]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[5]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[6]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[7]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[8]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[9]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_EOP_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA1, cpu_to_be32(data[10]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA0, cpu_to_be32(data[11]),
		      MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DATA_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_WEN_MASK);

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_EOP_MASK);

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x0,
			 MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x1,
			 MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE, 0x0,
			 MCHP_GPONOLTMAC_AXI_OMCI_TX_CFG_DONE_MASK);

	return 0;
}

int mchp_gponoltmac_axi_alloc_id_recv_enable(struct mchp_gpon_dev *gpon_dev, u16 alloc_id, u16 enable)
{
	struct mchp_gponoltmac_axi_priv *p;
	unsigned long memid;
	unsigned int slots = MEMID_SLOTS_DDR;
	int bitval;

	p = (struct mchp_gponoltmac_axi_priv *)&gpon_dev->priv;

	/* Alloc IDs are 12 bits; reject anything the bitmap cannot index. */
	if (alloc_id > MAX_ALLOC_ID) {
		pr_warn("alloc id %u out of range (max %d)\n", alloc_id, MAX_ALLOC_ID);
		return -EINVAL;
	}

	pr_debug("try alloc id : %02x mapping ##########\n", alloc_id);

	if (!enable) {
		int slot;
		int ret = 0;

		bitval = test_bit(alloc_id, p->alloc_id_bitmap);
		if (!bitval) {
			pr_debug("alloc id %02x is not mapped\n", alloc_id);
			return -ENOENT;
		}

		/* Find the MEMID slot that holds this alloc ID. */
		for (slot = 0; slot < (int)slots; slot++) {
			if (test_bit(slot, p->memid_bitmap) &&
			    p->alloc_id_mapped[slot] == alloc_id)
				break;
		}

		if (slot == (int)slots) {
			pr_err("alloc id %02x marked mapped but no MEMID holds it\n", alloc_id);
			ret = -ENOENT;
		} else {
			/* Release the slot so it can be reused. */
			clear_bit(slot, p->memid_bitmap);
			p->alloc_id_mapped[slot] = 0;
			pr_debug("Removing memid %d mapping for alloc id %02x\n", slot, alloc_id);
		}

		clear_bit(alloc_id, p->alloc_id_bitmap);

		// Lets not do omci things here
		// mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_PORT_ID, 0,
		//		 MCHP_GPONOLTMAC_AXI_OMCI_PORT_ID_MASK); /* 0 to not recv */
		return ret;
	}

	if (test_bit(alloc_id, p->alloc_id_bitmap)) {
		pr_debug("Alloc ID %02x already mapped\n", alloc_id);
		return -EEXIST;
	}

	memid = find_first_zero_bit(p->memid_bitmap, slots);

	/* find_first_zero_bit() returns the size passed in when every slot is in use. */
	if (memid >= slots) {
		pr_err("No Free MEMID (%u slots)\n", slots);
		return -ENOSPC;
	}

	set_bit(memid, p->memid_bitmap);
	set_bit(alloc_id, p->alloc_id_bitmap);
	p->alloc_id_mapped[memid] = alloc_id;

	pr_debug("########## alloc id : %02x mapped to memid : %lu\n", alloc_id, memid);
	return 0;
}

int mchp_gponoltmac_axi_omci_recv_config(struct mchp_gpon_dev *gpon_dev, u16 alloc_id, u16 gem_id,
				   u16 enable)
{
	struct mchp_gponoltmac_axi_priv *p;

	p = (struct mchp_gponoltmac_axi_priv *)&gpon_dev->priv;

	if (alloc_id > MAX_ALLOC_ID) {
		pr_warn("alloc id %u out of range (max %d)\n", alloc_id, MAX_ALLOC_ID);
		return -EINVAL;
	}

	if (enable && gem_id > MAX_GEM_ID) {
		pr_warn("gem id %u out of range (max %d)\n", gem_id, MAX_GEM_ID);
		return -EINVAL;
	}

	/* The alloc ID must already be mapped (alloc_id_recv_enable), for both set and unset. */
	if (!test_bit(alloc_id, p->alloc_id_bitmap)) {
		pr_warn("alloc id %02x is not mapped, OMCI gem mapping not changed\n", alloc_id);
		return -ENOENT;
	}

	/* Unset uses gem_id 0 with the same two registers. */
	if (!enable)
		gem_id = 0;

	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_PORT_ID, gem_id, MCHP_GPONOLTMAC_AXI_OMCI_PORT_ID_MASK);
	mchp_gpon_set(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_PORT_ONU_ID, alloc_id,
		      MCHP_GPONOLTMAC_AXI_OMCI_PORT_ONU_ID_MASK);

	pr_debug("OMCI_PORT_ID/ONU_ID reg set: gem %u -> alloc id %02x (enable=%u)\n",
		 gem_id, alloc_id, enable);
	return 0;
}

int mchp_gponoltmac_axi_recv_omci_msg(struct mchp_gpon_dev *gpon_dev, u16 *gem_id, u8 *rx_omci_msg)
{
	int omci_status;
	u32 rx_omci_msg_u32[OMCI_MSG_SIZE / sizeof(u32)];
	u32 crc;

	omci_status = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_AVAIL,
				    MCHP_GPONOLTMAC_AXI_OMCI_RX_AVAIL_MASK);

	if (!omci_status)
		return -ENOMSG;

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);

	/* Read GEM ID after first 0->1 in read en*/
	*gem_id = mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX, MCHP_GPONOLTMAC_AXI_OMCI_RX_XID_MASK);
	rx_omci_msg_u32[0] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[1] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	rx_omci_msg_u32[2] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[3] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	rx_omci_msg_u32[4] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[5] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	rx_omci_msg_u32[6] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[7] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	rx_omci_msg_u32[8] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[9] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
						       MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x1, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);
	rx_omci_msg_u32[10] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA1,
							MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));
	rx_omci_msg_u32[11] = cpu_to_be32(mchp_gpon_get(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA0,
							MCHP_GPONOLTMAC_AXI_OMCI_RX_DATA_MASK));

	mchp_gpon_set_sf(gpon_dev, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN, 0x0, MCHP_GPONOLTMAC_AXI_OMCI_READ_EN_MASK);

	memcpy(rx_omci_msg, rx_omci_msg_u32, OMCI_MSG_SIZE);

	crc = omci_crc32((u8 *)rx_omci_msg_u32, 44);

	if (crc != be32_to_cpu(rx_omci_msg_u32[11])) {
		pr_debug("OMCI calc crc : %08x msg crc %08x\n", crc,
			 be32_to_cpu(rx_omci_msg_u32[11]));

		/* GEM ID once in the header; the frame follows, 16 bytes per row. */
		pr_warn("OMCI crc failed [%04x]\n", *gem_id);
		print_hex_dump(KERN_WARNING, "  ", DUMP_PREFIX_NONE, 16, 1,
			       rx_omci_msg, OMCI_MSG_SIZE, false);
		return -EFAULT;
	}

	return 0;
}

/*
 * Backend operations table for the memory-mapped AXI interface.
 *
 * Selected by device tree property `gpon_interface = "axi"` (also the
 * default when the property is absent).
 */
const struct mchp_gpon_ops mchp_gponoltmac_axi_ops = {
	.name                 = "axi",

	.device_init          = mchp_gponoltmac_axi_device_init,

	.ploam_xmit           = mchp_gponoltmac_axi_ploam_xmit,
	.recv_ploam_msg       = mchp_gponoltmac_axi_recv_ploam_msg,
	.enable_ploam_intr    = mchp_gponoltmac_axi_enable_ploam_intr,
	.disable_ploam_intr   = mchp_gponoltmac_axi_disable_ploam_intr,
	.get_ploam_status     = mchp_gponoltmac_axi_get_ploam_status,

	.omci_xmit            = mchp_gponoltmac_axi_omci_xmit,
	.recv_omci_msg        = mchp_gponoltmac_axi_recv_omci_msg,
	.omci_recv_config     = mchp_gponoltmac_axi_omci_recv_config,
	.alloc_id_recv_enable = mchp_gponoltmac_axi_alloc_id_recv_enable,
	.enable_omci_intr     = mchp_gponoltmac_axi_enable_omci_intr,
	.disable_omci_intr    = mchp_gponoltmac_axi_disable_omci_intr,
	.get_omci_status      = mchp_gponoltmac_axi_get_omci_status,

	.dba_start            = mchp_gponoltmac_axi_dba_start,
	.dba_stop             = mchp_gponoltmac_axi_dba_stop,
	.dba_set_single       = mchp_gponoltmac_axi_dba_set_single,
	.dba_get_dbru_info    = mchp_gponoltmac_axi_dba_get_dbru_info,
	.enable_dba_intr      = mchp_gponoltmac_axi_enable_dba_intr,
	.disable_dba_intr     = mchp_gponoltmac_axi_disable_dba_intr,
	.get_dba_status       = mchp_gponoltmac_axi_get_dba_status,

	.sn_request           = mchp_gpon_sn_request,
	.ranging_request      = mchp_gponoltmac_axi_ranging_request,
	.get_ranging_tx_ts    = mchp_gponoltmac_axi_get_ranging_tx_ts,
	.get_ranging_rx_ts    = mchp_gponoltmac_axi_get_ranging_rx_ts,
};
