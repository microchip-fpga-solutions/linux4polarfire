// SPDX-License-Identifier: GPL-2.0
/*
 * Microchip GPON driver
 *
 * Copyright (C) 2026 Microchip Technology Inc. and its subsidiaries.
 *
 * Author: svc-fpga-sol <svc-fpga-sol@microchip.com>
 *
 */

#include "microchip-gponoltmac.h"
#include "microchip-gponoltmac-axi.h"
#include "microchip-gponoltmac-cmds.h"
#include "microchip-gponoltmac-ops.h"
#include <linux/version.h>
#include "microchip-gponoltmac-buildinfo.h"
#include <linux/vmalloc.h>
#include <linux/build_bug.h>
#include <linux/stddef.h>

/* Guard the DBA shared-memory layout shared with the userspace libraries
 * (microchip-gponoltmac-cmds.h). A change here breaks the SDK/kernel ABI.
 */
static_assert(sizeof(struct mchp_gpon_dba_cycle_allocation) == 3152);
static_assert(sizeof(struct mchp_gpon_dba_allocation) == 50448);
static_assert(offsetof(struct mchp_gpon_dba_cycle_allocation, daid_bitmap) == 8);
static_assert(offsetof(struct mchp_gpon_dba_cycle_allocation, sn_rang_req) == 72);
static_assert(offsetof(struct mchp_gpon_dba_allocation, dca) == 16);

/* Kernel module version (reported by MCHP_GPON_GET_VERSION). */
#define MCHP_GPON_DRV_VERSION "0.0.0"

/*
 * DBA buffer allocation (the mchp_gpon_dba_allocation shared with userspace):
 *   vmalloc      (default) virtually contiguous, physical pages may be scattered.
 *                Never fails from fragmentation. Mapped with remap_vmalloc_range().
 *   alloc_pages  physically contiguous pages (order-based). Kept for compatibility;
 *                can fail when memory is fragmented. Mapped with remap_pfn_range().
 * The buffer is only accessed by the CPU (no DMA address is programmed).
 */
static char *dba_mem = "vmalloc";
module_param(dba_mem, charp, 0444);
MODULE_PARM_DESC(dba_mem,
		 "DBA buffer allocation: \"vmalloc\" (default) or \"alloc_pages\" (physically contiguous)");

/*
 * Select the GPON backend ops table from the device tree property
 * "gpon_interface".  The property must be provided by the device tree.
 *
 *   gpon_interface = "axi";      -> mchp_gponoltmac_axi_ops
 */
static const struct mchp_gpon_ops *mchp_gpon_select_ops(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	const char *iface = NULL;
	int ret;

	if (!np) {
		dev_err(&pdev->dev, "no device tree node, gpon_interface unavailable\n");
		return NULL;
	}

	ret = of_property_read_string(np, "gpon_interface", &iface);
	if (ret) {
		dev_err(&pdev->dev, "missing gpon_interface property in device tree\n");
		return NULL;
	}

	if (!strcmp(iface, "axi"))
		return &mchp_gponoltmac_axi_ops;

	dev_err(&pdev->dev, "unknown gpon_interface \"%s\"\n", iface);
	return NULL;
}

static int ploam_fifo_remove_msg(struct ploam_fifo *pf, u8 *msg)
{
	mutex_lock(&pf->m);
	if (pf->count  == 0) {
		mutex_unlock(&pf->m);
		pr_debug("Ploam fifo empty\n");
		return -ENOMSG;
	}

	pr_debug("Getting ploam from %d\n", pf->tail);
	memcpy(msg, pf->msg[pf->tail].msg, PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE);
	pf->tail++;

	if (pf->tail == pf->num_elements)
		pf->tail = 0;

	pf->count--;

	pr_debug("After Getting pf->tail %d\n", pf->tail);
	mutex_unlock(&pf->m);

	return 0;
}

static int ploam_fifo_add_msg(struct ploam_fifo *pf, u8 *msg)
{
	mutex_lock(&pf->m);

	if (pf->count  == pf->num_elements) {
		mutex_unlock(&pf->m);
		pr_warn("Ploam fifo full\n");
		return -ENOMEM;
	}

	pr_debug("Adding ploam at %d\n", pf->head);
	memcpy(pf->msg[pf->head].msg, msg, PLOAM_MSG_SIZE);
	memcpy(&pf->msg[pf->head].msg[PLOAM_MSG_SIZE], &msg[PLOAM_MSG_SIZE], PLOAM_MSG_TS_SIZE);
	pf->head++;

	if (pf->head == pf->num_elements)
		pf->head = 0;

	pf->count++;

	pr_debug(" After adding pf->head %d\n", pf->head);

	mutex_unlock(&pf->m);

	return 0;
}

static struct ploam_fifo *ploam_fifo_alloc(int n)
{
	struct ploam_fifo *f;

	f = kzalloc(sizeof(*f) + n * sizeof(struct ploam_msg), GFP_KERNEL);

	f->num_elements = n;
	mutex_init(&f->m);

	pr_debug("Ploam fifo alloc with n : %d\n", f->num_elements);
	return f;
}

static void ploam_fifo_delete(struct ploam_fifo *f)
{
	kfree(f);
}

static int omci_fifo_remove_msg(struct omci_fifo *omcif, u16 *gem_id, u8 *msg)
{
	mutex_lock(&omcif->m);
	if (omcif->count  == 0) {
		mutex_unlock(&omcif->m);
		pr_debug("omci fifo empty\n");
		return -ENOMSG;
	}

	pr_debug("Getting omci from %d\n", omcif->tail);
	memcpy(msg, omcif->msg[omcif->tail].msg, OMCI_MSG_SIZE);
	*gem_id = omcif->msg[omcif->tail].gem_id;
	omcif->tail++;

	if (omcif->tail == omcif->num_elements)
		omcif->tail = 0;

	omcif->count--;

	pr_debug("OMCI After Getting omcif->tail %d\n", omcif->tail);
	mutex_unlock(&omcif->m);

	return 0;
}

static int omci_fifo_add_msg(struct omci_fifo *omcif, u16 gem_id, u8 *msg)
{
	mutex_lock(&omcif->m);

	if (omcif->count  == omcif->num_elements) {
		mutex_unlock(&omcif->m);
		pr_warn("omci fifo full\n");
		return -ENOMEM;
	}

	pr_debug("Adding omci at %d\n", omcif->head);
	memcpy(omcif->msg[omcif->head].msg, msg, OMCI_MSG_SIZE);
	omcif->msg[omcif->head].gem_id = gem_id;
	omcif->head++;

	if (omcif->head == omcif->num_elements)
		omcif->head = 0;

	omcif->count++;

	pr_debug("OMCI After adding omcif->head %d\n", omcif->head);

	mutex_unlock(&omcif->m);

	return 0;
}

static struct omci_fifo *omci_fifo_alloc(int n)
{
	struct omci_fifo *f;

	f = kzalloc(sizeof(*f) + n * sizeof(struct omci_msg), GFP_KERNEL);

	f->num_elements = n;
	mutex_init(&f->m);

	pr_debug("omci fifo alloc with n : %d\n", f->num_elements);
	return f;
}

static void __maybe_unused omci_fifo_delete(struct omci_fifo *f)
{
	kfree(f);
}

static int mchp_chardev_gpon_open(struct inode *inode, struct file *filp)
{
	pr_debug("mchp_gpon open with minor : %u\n", iminor(inode));
	filp->private_data = container_of(inode->i_cdev, struct mchp_gpon_dev, cdev);

	return 0;
}

static int mchp_chardev_gpon_release(struct inode *inode, struct file *filp)
{
	pr_debug("mchp_gpon release\n");

	return 0;
}

static int mchp_gpon_dba_clear(struct mchp_gpon_dev *gpon_dev)
{
	return 0;
}

static unsigned int dbru_queue_pop_batch(struct dbru_queue *q,
					 struct mchp_gpon_dbru_entry *out,
					 unsigned int max);

static long mchp_gpon_unlocked_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	struct mchp_gpon_config_cmd_resp config_cmd;
	struct mchp_gpon_config_cmd_resp *gpon_conf = NULL;
	struct mchp_gpon_dev *gpon_dev = NULL;
	struct mchp_gpon_ploam_xmit *pmsg;
	struct mchp_gpon_ploam_recv *prmsg;
	struct mchp_gpon_omci_recv *ormsg;
	struct mchp_gpon_ploam_recv_batch *pbatch;
	struct mchp_gpon_omci_recv_batch *obatch;
	struct mchp_gpon_ranging_request *r_req;
	struct mchp_gpon_dba_start_stop *dss;
	struct mchp_gpon_ranging_xmit_ts *rtxts;
	struct mchp_gpon_omci_xmit *omsg;
	struct mchp_gpon_omci_recv_config *orecv;
	struct mchp_gpon_alloc_id_recv_config *aid_recv;
	struct mchp_gpon_eventfd *efd;
	struct eventfd_ctx *rxec;
	int copy_ret;
	int ioctl_ret = 0;
	int ret;
	u8 p_msg[PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE];
	u8 o_msg[OMCI_MSG_SIZE];
	u16 gem_id;

	if (cmd != MCHP_GPON_CONFIG_CMD) {
		pr_debug("cmd : %08x MCHP_GPON_CONFIG_CMD : %08lx\n", cmd, MCHP_GPON_CONFIG_CMD);
		return -EINVAL;
	}

	gpon_dev = filp->private_data;

	if (!gpon_dev)
		return -EINVAL;

	pr_debug("mchp_gpon ioctl cmd : %08x\n", cmd);

	copy_ret = copy_from_user((void *)&config_cmd, (const void __user *)arg,
				  sizeof(config_cmd));
	if (copy_ret)
		return -EFAULT;
	mutex_lock(&gpon_dev->gpon_dev_mutex);
	gpon_conf = (struct mchp_gpon_config_cmd_resp *)gpon_dev->gpon_config_buff;
	/* Each device has its config buffer */
	dev_dbg(&gpon_dev->pdev->dev, "gpon_conf :%p\n", gpon_conf);
	dev_dbg(&gpon_dev->pdev->dev, "Copying from user buffer with conf size : %u\n",
		be16_to_cpu(config_cmd.gpon_config_size));

	if (be16_to_cpu(config_cmd.gpon_config_size) > MAX_GPON_CONFIG_SIZE) {
		pr_warn("config size %d for cmd %d exceeds MAX_GPON_CONFIG_SIZE (%d)\n",
			be16_to_cpu(config_cmd.gpon_config_size), config_cmd.cmd,
			MAX_GPON_CONFIG_SIZE);
		mutex_unlock(&gpon_dev->gpon_dev_mutex);
		return -EINVAL;
	}

	copy_ret = copy_from_user((void *)gpon_conf, (const void __user *)arg, sizeof(config_cmd)
				  + be16_to_cpu(config_cmd.gpon_config_size));
	if (copy_ret) {
		mutex_unlock(&gpon_dev->gpon_dev_mutex);
		return -EFAULT;
	}
	dev_dbg(&gpon_dev->pdev->dev, "cmd is  %d\n", gpon_conf->cmd);
	switch (gpon_conf->cmd) {
	case MCHP_GPON_XMIT_PLOAM:
	pmsg = (struct mchp_gpon_ploam_xmit *)gpon_conf->gpon_config_data;
	pr_debug("Xmit Ploam: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x\n",
		 pmsg->msg[0], pmsg->msg[1], pmsg->msg[2], pmsg->msg[3],
			pmsg->msg[4], pmsg->msg[5], pmsg->msg[6], pmsg->msg[7],
			pmsg->msg[8], pmsg->msg[9], pmsg->msg[10], pmsg->msg[11]);
	ioctl_ret = gpon_dev->ops->ploam_xmit(gpon_dev, pmsg->msg);
	break;

	case MCHP_GPON_RECV_PLOAM:
	pr_debug("IOCTL recv ploam\n");
	ret = ploam_fifo_remove_msg(gpon_dev->pr, p_msg);
	if (ret == 0) {
		pr_debug("Copying ploam message to user buffer %02x %02x %02x %02x.......\n",
			 p_msg[0], p_msg[1], p_msg[2], p_msg[3]);
		prmsg = (struct mchp_gpon_ploam_recv *)gpon_conf->gpon_config_data;
		prmsg->msg_valid = 1;
		memcpy(prmsg->msg, p_msg, PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE);
		copy_ret = copy_to_user((void * __user)arg + sizeof(config_cmd),
					gpon_conf->gpon_config_data,
					sizeof(struct mchp_gpon_ploam_recv));
	}
	break;

	case MCHP_GPON_SN_REQ:
	pr_info("Serial Number Request\n");
	gpon_dev->sn_req = 1;
	mchp_gpon_sn_request(gpon_dev);
	break;

	case MCHP_GPON_RANGING_REQ:
	pr_info("Ranging Request\n");
	r_req = (struct mchp_gpon_ranging_request *)gpon_conf->gpon_config_data;
	gpon_dev->ranging_onu_id = r_req->onu_id;
	gpon_dev->ranging_req = 1;
	gpon_dev->ops->ranging_request(gpon_dev, r_req->onu_id);
	break;

	case MCHP_GPON_DBA_START_STOP:
	dss = (struct mchp_gpon_dba_start_stop *)gpon_conf->gpon_config_data;

	gpon_dev->dba_running = dss->start_stop;
	if (dss->start_stop) {
		gpon_dev->ops->dba_start(gpon_dev, dss->dba_cycle_len);
	} else {
		gpon_dev->ops->dba_stop(gpon_dev);
		mchp_gpon_dba_clear(gpon_dev);
	}

	break;

	case MCHP_GPON_GET_RANGING_XMIT_TS:
	rtxts = (struct mchp_gpon_ranging_xmit_ts *)gpon_conf->gpon_config_data;
	gpon_dev->ops->get_ranging_tx_ts(gpon_dev, rtxts->onu_id, &rtxts->sfc, &rtxts->bits,
					  &rtxts->bytes_count);
	gpon_dev->ops->get_ranging_rx_ts(gpon_dev, rtxts->onu_id, &rtxts->rx_sfc, &rtxts->rx_bits);
	pr_debug("Tx onuid : %08x sfc : %08x bits : %08x\n", rtxts->onu_id, rtxts->sfc,
		 rtxts->bits);
	pr_debug("Rx onuid : %08x sfc : %08x bits : %08x\n", rtxts->onu_id, rtxts->rx_sfc,
		 rtxts->rx_bits);
	copy_ret = copy_to_user((void * __user)arg + sizeof(config_cmd),
				gpon_conf->gpon_config_data,
				sizeof(struct mchp_gpon_ranging_xmit_ts));
	break;

	case MCHP_GPON_XMIT_OMCI:
	omsg = (struct mchp_gpon_omci_xmit *)gpon_conf->gpon_config_data;
	ioctl_ret = gpon_dev->ops->omci_xmit(gpon_dev, be16_to_cpu(omsg->gem_id), omsg->msg);
	pr_debug("Xmit omci [%04x] :\n", be16_to_cpu(omsg->gem_id));
	print_hex_dump_debug("                   ", DUMP_PREFIX_NONE, 16, 1,
			     omsg->msg, OMCI_MSG_SIZE, false);

	break;

	case MCHP_GPON_RECV_OMCI:
	pr_debug("IOCTL recv omci\n");
	ret = omci_fifo_remove_msg(gpon_dev->omcir, &gem_id, o_msg);
	if (ret == 0) {
		pr_debug("omci to user gem %02x: %02x %02x %02x %02x...\n",
			 gem_id, o_msg[0], o_msg[1], o_msg[2], o_msg[3]);
		ormsg = (struct mchp_gpon_omci_recv *)gpon_conf->gpon_config_data;
		ormsg->msg_valid = 1;
		ormsg->gem_id = gem_id;
		memcpy(ormsg->msg, o_msg, OMCI_MSG_SIZE);
		copy_ret = copy_to_user((void * __user)arg + sizeof(config_cmd),
					gpon_conf->gpon_config_data,
					sizeof(struct mchp_gpon_omci_recv));
	}
	break;

	case MCHP_GPON_RECV_PLOAM_BATCH: {
	u16 max_bytes, n = 0;

	pbatch = (struct mchp_gpon_ploam_recv_batch *)gpon_conf->gpon_config_data;
	/* Read the budget before the reply overwrites the header. */
	max_bytes = min_t(u16, pbatch->max_bytes,
			  MAX_GPON_CONFIG_SIZE - sizeof(*pbatch));

	/* Pop only while the next entry fits, so no FIFO entry is lost. */
	while ((size_t)(n + 1) * sizeof(struct mchp_gpon_ploam_recv) <= max_bytes &&
	       ploam_fifo_remove_msg(gpon_dev->pr, p_msg) == 0) {
		pbatch->msg[n].msg_valid = 1;
		memcpy(pbatch->msg[n].msg, p_msg, PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE);
		n++;
	}
	pbatch->num_msgs = n;
	copy_ret = copy_to_user((void __user *)arg + sizeof(config_cmd),
				gpon_conf->gpon_config_data,
				sizeof(*pbatch) + (size_t)n * sizeof(struct mchp_gpon_ploam_recv));
	}
	break;

	case MCHP_GPON_GET_VERSION:
	/* Build time is intentionally embedded; the kernel warns on __DATE__/__TIME__. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdate-time"
	scnprintf((char *)gpon_conf->gpon_config_data, MCHP_GPON_VERSION_LEN,
		  "version: %s  Build: %s", MCHP_GPON_DRV_VERSION, MCHP_GPON_BUILD_TIME);
#pragma GCC diagnostic pop
	copy_ret = copy_to_user((void __user *)arg + sizeof(config_cmd),
				gpon_conf->gpon_config_data, MCHP_GPON_VERSION_LEN);
	break;

	case MCHP_GPON_RECV_DBRU_BATCH: {
	struct mchp_gpon_dbru_recv_batch *dbatch;
	unsigned int n;
	u16 max_bytes;

	dbatch = (struct mchp_gpon_dbru_recv_batch *)gpon_conf->gpon_config_data;
	max_bytes = min_t(u16, dbatch->max_bytes,
			  MAX_GPON_CONFIG_SIZE - sizeof(*dbatch));
	n = dbru_queue_pop_batch(&gpon_dev->dbru_q, dbatch->entry,
				 max_bytes / sizeof(struct mchp_gpon_dbru_entry));
	dbatch->num_entries = n;
	copy_ret = copy_to_user((void __user *)arg + sizeof(config_cmd),
				gpon_conf->gpon_config_data,
				sizeof(*dbatch) + n * sizeof(struct mchp_gpon_dbru_entry));
	}
	break;

	case MCHP_GPON_RECV_OMCI_BATCH: {
	u16 max_bytes, n = 0;

	obatch = (struct mchp_gpon_omci_recv_batch *)gpon_conf->gpon_config_data;
	max_bytes = min_t(u16, obatch->max_bytes,
			  MAX_GPON_CONFIG_SIZE - sizeof(*obatch));

	while ((size_t)(n + 1) * sizeof(struct mchp_gpon_omci_recv) <= max_bytes &&
	       omci_fifo_remove_msg(gpon_dev->omcir, &gem_id, o_msg) == 0) {
		obatch->msg[n].msg_valid = 1;
		obatch->msg[n].gem_id = gem_id;
		memcpy(obatch->msg[n].msg, o_msg, OMCI_MSG_SIZE);
		n++;
	}
	obatch->num_msgs = n;
	copy_ret = copy_to_user((void __user *)arg + sizeof(config_cmd),
				gpon_conf->gpon_config_data,
				sizeof(*obatch) + (size_t)n * sizeof(struct mchp_gpon_omci_recv));
	}
	break;

	case MCHP_GPON_RECV_OMCI_CONFIG:
	orecv = (struct mchp_gpon_omci_recv_config *)gpon_conf->gpon_config_data;
	pr_debug("gem id : %02x, Enable recv : %02x\n", be16_to_cpu(orecv->gem_id),
		 be16_to_cpu(orecv->enable));
	gpon_dev->ops->omci_recv_config(gpon_dev, be16_to_cpu(orecv->alloc_id),
					 be16_to_cpu(orecv->gem_id), be16_to_cpu(orecv->enable));
	break;

	case MCHP_GPON_RECV_ALLOC_ID_CONFIG:
	aid_recv = (struct mchp_gpon_alloc_id_recv_config *)gpon_conf->gpon_config_data;
	pr_debug("alloc id : %02x, Enable recv : %02x\n", be16_to_cpu(aid_recv->alloc_id),
		 be16_to_cpu(aid_recv->enable));
	gpon_dev->ops->alloc_id_recv_enable(gpon_dev, be16_to_cpu(aid_recv->alloc_id),
					     be16_to_cpu(aid_recv->enable));
	break;

	case MCHP_GPON_SET_PARAM:
	break;

	case MCHP_GPON_EVENTFD:
	efd = (struct mchp_gpon_eventfd *)gpon_conf->gpon_config_data;
	pr_info("gpon eventfd : gp : %d efd : %d\n", efd->gp, efd->efd);
	if (efd->gp) {
		mutex_lock(&gpon_dev->rx_eventfd_ctx_mutex);
		gpon_dev->rx_eventfd_ctx = eventfd_ctx_fdget(efd->efd);
		pr_debug("rx_eventfd_ctx : %p\n", gpon_dev->rx_eventfd_ctx);
		if (IS_ERR(gpon_dev->rx_eventfd_ctx)) {
			pr_err("Error getting eventfd\n");
			gpon_dev->rx_eventfd_ctx = NULL;
		}
		mutex_unlock(&gpon_dev->rx_eventfd_ctx_mutex);
	} else {
		mutex_lock(&gpon_dev->rx_eventfd_ctx_mutex);
		if (gpon_dev->rx_eventfd_ctx) {
			rxec = gpon_dev->rx_eventfd_ctx;
			gpon_dev->rx_eventfd_ctx = NULL;
			eventfd_ctx_put(rxec);
		} else {
			pr_debug("eventfd ctx is NULL, not using put\n");
		}
		mutex_unlock(&gpon_dev->rx_eventfd_ctx_mutex);
	}
	break;

	default:
	pr_warn("Unknown config cmd : %d\n", gpon_conf->cmd);
	ioctl_ret = -EINVAL;
	break;
	}

	/* Report a failed copy_to_user() of the reply to userspace. */
	if (!ioctl_ret && copy_ret)
		ioctl_ret = -EFAULT;

	dev_dbg(&gpon_dev->pdev->dev, "ioctl ret : %d\n", ioctl_ret);

	mutex_unlock(&gpon_dev->gpon_dev_mutex);

	if (ioctl_ret)
		dev_dbg(&gpon_dev->pdev->dev, "cmd failed with err : %d\n", ioctl_ret);

	return ioctl_ret;
}

static int mchp_chardev_gpon_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct mchp_gpon_dev *gpon_dev;
	unsigned long size;
	int ret;

	gpon_dev = filp->private_data;
	if (!gpon_dev->da)
		return -ENOMEM;

	/* Round the DBA structure up to whole pages: mmap works in pages.
	 * The DBA buffer is allocated page-wise (alloc_contiguous_bytes), so
	 * this never maps past the allocation. Replaces the former fixed
	 * 28672 (7 pages), too small for DBAC_MAX_NUM_ALLOC_ID = 512.
	 */
	size = PAGE_ALIGN(sizeof(struct mchp_gpon_dba_allocation));

	pr_debug("kernel sizeof(mchp_gpon_dba_cycle_allocation) = %zu\n",
		 sizeof(struct mchp_gpon_dba_cycle_allocation));
	pr_debug("kernel sizeof(mchp_gpon_dba_allocation) = %zu\n",
		 sizeof(struct mchp_gpon_dba_allocation));

	// Ensure the userspace mapping doesn't exceed allocation
	if ((vma->vm_end - vma->vm_start) > size) {
		pr_err("mmap size %lu as greater size %lu\n", vma->vm_end - vma->vm_start, size);
		return -EINVAL;
	}

	if (gpon_dev->dba_mem_vmalloc)
		ret = remap_vmalloc_range(vma, gpon_dev->da, 0);
	else
		ret = remap_pfn_range(vma, vma->vm_start, page_to_pfn(gpon_dev->da_page),
				      vma->vm_end - vma->vm_start, vma->vm_page_prot);

	pr_debug("mmap ret after remap_pfn_range\n");

	return ret;
}

static const struct file_operations mchp_gpon_ops = {
	.owner = THIS_MODULE,
	.open = mchp_chardev_gpon_open,
	.release = mchp_chardev_gpon_release,
	.mmap = mchp_chardev_gpon_mmap,
	.unlocked_ioctl = mchp_gpon_unlocked_ioctl,
};

static int class_device_count(const struct class *class)
{
	struct class_dev_iter iter;
	struct device *dev;
	int count = 0;

	if (!class)
		return -EINVAL;

	class_dev_iter_init(&iter, class, NULL, NULL);
	while ((dev = class_dev_iter_next(&iter)))
		count++;

	class_dev_iter_exit(&iter);

	return count;
}

static int mchp_gpon_class_destroy(struct class *class)
{
	int count;

	if (!class)
		return -EINVAL;

	count = class_device_count(class);

	if (count == 0)
		class_destroy(class);

	return 0;
}

static int mchp_gpon_cdevice_init(struct mchp_gpon_dev *gpon_dev)
{
	struct device *classdev;
	static struct class *local_class;
	int error;
	int mchp_gpon_major;

	error = alloc_chrdev_region(&gpon_dev->dev, 0, MCHP_GPON_NUM_CHARDEVS,
				    MCHP_GPON_CHARDEV_NAME);

	if (error) {
		dev_dbg(&gpon_dev->pdev->dev, "Alloc chrdev Failed with error : %d\n", error);
		return -EINVAL;
	}

	mchp_gpon_major = MAJOR(gpon_dev->dev);
	dev_dbg(&gpon_dev->pdev->dev, "Alloc chrdev success with majorno : %d\n", mchp_gpon_major);

	cdev_init(&gpon_dev->cdev, &mchp_gpon_ops);
	error = cdev_add(&gpon_dev->cdev, gpon_dev->dev, 1);

	if (error) {
		dev_dbg(&gpon_dev->pdev->dev, "%s : Failed to add char device\n",
			gpon_dev->cdevname);
		return error;
	}

	if (!local_class) {
		local_class = class_create(MCHP_GPON_CHARDEV_CLASS_NAME);
		if (IS_ERR(local_class)) {
			dev_dbg(&gpon_dev->pdev->dev, "%s : Failed to create class\n",
				MCHP_GPON_CHARDEV_CLASS_NAME);
			return PTR_ERR(local_class);
		}
	}

	gpon_dev->class = local_class;

	classdev = device_create(gpon_dev->class, NULL, gpon_dev->dev, NULL,
				 "%s", gpon_dev->cdevname);
	if (IS_ERR(classdev)) {
		dev_dbg(&gpon_dev->pdev->dev, "%s : Failed to create device\n", gpon_dev->cdevname);
		mchp_gpon_class_destroy(gpon_dev->class);
		return PTR_ERR(classdev);
	}

	return 0;
}

static int mchp_gpon_cdevice_exit(struct mchp_gpon_dev *gpon_dev)
{
	device_destroy(gpon_dev->class, gpon_dev->dev);
	cdev_del(&gpon_dev->cdev);
	mchp_gpon_class_destroy(gpon_dev->class);
	unregister_chrdev_region(gpon_dev->dev, MCHP_GPON_NUM_CHARDEVS);

	return 0;
}

static int get_dt_node_addr(struct platform_device *pdev, u64 *nodeaddr)
{
	struct device_node *np = pdev->dev.of_node;
	const __be32 *addr;
	u64 unit_address;

	if (!np) {
		dev_err(&pdev->dev, "No device tree node found\n");
		return -ENODEV;
	}

	addr = of_get_address(np, 0, NULL, NULL);
	if (!addr) {
		dev_err(&pdev->dev, "Failed to get device node address\n");
		return -ENODEV;
	}

	unit_address = of_translate_address(np, addr);

	if (unit_address == OF_BAD_ADDR) {
		dev_err(&pdev->dev, "Failed to get device node address\n");
		return -ENODEV;
	}

	*nodeaddr = unit_address;

	return 0;
}

#if DBRU
static int zero_dbru_count;

/* Interrupt context. Drops the entry (and counts it) when the ring is full. */
static void dbru_queue_push(struct dbru_queue *q, u16 alloc_id, u32 dbru_val)
{
	unsigned long flags;

	spin_lock_irqsave(&q->lock, flags);
	if (q->count == DBRU_QUEUE_LEN) {
		q->dropped++;
	} else {
		q->e[q->tail].alloc_id = alloc_id;
		q->e[q->tail].dbru_val = dbru_val;
		q->tail = (q->tail + 1) % DBRU_QUEUE_LEN;
		q->count++;
	}
	spin_unlock_irqrestore(&q->lock, flags);
}

static int mchp_gpon_dba_dbru_get(struct mchp_gpon_dev *gpon_dev)
{
	unsigned long *rd = gpon_dev->dbru_bitmap[gpon_dev->dbru_fill ^ 1];
	unsigned long i;
	u32 dbru_info;

	/* Read the alloc-IDs requested in the previous DBA cycle and clear
	 * each bit, so the bitmap is empty when it becomes the fill bitmap.
	 */
	for_each_set_bit(i, rd, NUM_ALLOC_ID) {
		clear_bit(i, rd);
		dbru_info = gpon_dev->ops->dba_get_dbru_info(gpon_dev, i);
		if (dbru_info) {
			dbru_queue_push(&gpon_dev->dbru_q, (u16)i, dbru_info);
			pr_debug("DBRU INFO: ALLOC ID: %02x DBRU VALUE: %08x\n", (unsigned int)i,
				 dbru_info);
			zero_dbru_count = 0;
		} else {
			zero_dbru_count++;
		}
	}

	return 0;
}
#endif

/* Copy up to 'max' queued entries into 'out' with at most two memcpy() calls
 * (the ring can wrap). Returns the number copied.
 */
static unsigned int dbru_queue_pop_batch(struct dbru_queue *q,
					 struct mchp_gpon_dbru_entry *out,
					 unsigned int max)
{
	unsigned long flags;
	unsigned int n, first;

	spin_lock_irqsave(&q->lock, flags);
	n = min(max, q->count);
	first = min(n, DBRU_QUEUE_LEN - q->head);
	memcpy(out, &q->e[q->head], first * sizeof(*out));
	memcpy(out + first, &q->e[0], (n - first) * sizeof(*out));
	q->head = (q->head + n) % DBRU_QUEUE_LEN;
	q->count -= n;
	spin_unlock_irqrestore(&q->lock, flags);

	return n;
}

/*
 * DBA behaviour when a SN request or a ranging request is pending.
 *   sn_rang_dba_skip_normal_grants:           1 = send no normal grants while the
 *                                     request is pending (default), 0 = send them.
 *   sn_rang_dba_empty_cycles_before_count:    number of empty DBA cycles to wait before
 *                                     the request is sent (default 3).
 */
static int sn_rang_dba_skip_normal_grants = 1;
module_param(sn_rang_dba_skip_normal_grants, int, 0644);
MODULE_PARM_DESC(sn_rang_dba_skip_normal_grants,
		 "Skip normal DBA grants while an SN/ranging request is pending (default 1)");

static int sn_rang_dba_empty_cycles_before_count = 3;
module_param(sn_rang_dba_empty_cycles_before_count, int, 0644);
MODULE_PARM_DESC(sn_rang_dba_empty_cycles_before_count,
		 "Empty DBA cycles to wait before sending an SN/ranging request (default 3)");

static int mchp_gpon_dba_si_set(struct mchp_gpon_dev *gpon_dev)
{
	int i, j;
	int skip_normal_grants = 0;
	struct mchp_gpon_dba_allocation *da;
	struct mchp_gpon_dba_cycle_allocation *dca;
	static int empty_dba_cycles;

	da = gpon_dev->da;

	if (!da) {
		pr_err("DBA memory not initialized\n");
		return 0;
	}

	if (da->dba_run == 0)
		return 0;

	if (da->dca_pi == da->dca_ci)
		return 0;

	dca = &da->dca[0];
	i = da->dca_ci;

	while (i != da->dca_pi) {
		if (dca[i].num == 0)
			i = (i + 1) == DBAC_FIFO_LEN ? 0 : (i + 1);
		else
			break;
	}

	if (dca[i].num == 0) {
		/* Did not find anything in the fifo to program DBA*/
	} else {
		if (dca[i].sn_rang_req == 1) {
			pr_debug("SN req\n");
			if (empty_dba_cycles == 0)
				empty_dba_cycles = sn_rang_dba_empty_cycles_before_count + 1;

			if (empty_dba_cycles == 1) {
				gpon_dev->ops->sn_request(gpon_dev);
				dca[i].sn_rang_req = 0;
				pr_info("SN Req Sent to Fabric\n");
			}
			empty_dba_cycles--;
			if (sn_rang_dba_skip_normal_grants) {
				pr_debug("SN req: skip normal grants, empty_dba_cycles %d\n",
					 empty_dba_cycles);
				skip_normal_grants = 1;
			}
		} else if (dca[i].sn_rang_req == 2) {
			pr_debug("Ranging req on onuid : %02x\n", dca[i].rang_onu_id);

			if (empty_dba_cycles == 0)
				empty_dba_cycles = sn_rang_dba_empty_cycles_before_count + 1;

			if (empty_dba_cycles == 1) {
				gpon_dev->ops->ranging_request(gpon_dev, dca[i].rang_onu_id);
				dca[i].sn_rang_req = 0;
				pr_info("Ranging Req Sent to Fabric\n");
			}
			empty_dba_cycles--;
			if (sn_rang_dba_skip_normal_grants) {
				pr_debug("Ranging req: skip normal grants, empty_dba_cycles %d\n",
					 empty_dba_cycles);
				skip_normal_grants = 1;
			}
		}

		if (!skip_normal_grants) {
			for (j = 0; j < DBAC_MAX_NUM_ALLOC_ID; j++) {
				if (dca[i].daid_bitmap[j / 32] & (1U << (j % 32))) {
					/* alloc_id comes from the application: skip anything the
					 * DBRU bitmap cannot index (valid 0..MAX_ALLOC_ID).
					 */
					if (dca[i].daid[j].alloc_id > MAX_ALLOC_ID) {
						pr_warn("dba: alloc id %u > max %d, skipped\n",
							dca[i].daid[j].alloc_id, MAX_ALLOC_ID);
						continue;
					}

					gpon_dev->ops->dba_set_single(gpon_dev,
								       dca[i].daid[j].onu_id,
							dca[i].daid[j].alloc_id,
							dca[i].daid[j].alloc_bytes,
							dca[i].daid[j].dbru_info);
					if (dca[i].daid[j].dbru_info)
						set_bit(dca[i].daid[j].alloc_id,
							gpon_dev->dbru_bitmap[gpon_dev->dbru_fill]);
				}
			}
			dca[i].num--;

			if (dca[i].num == 0)
				/* Next Consumer index from next DBA cycle */
				da->dca_ci = (i + 1) == DBAC_FIFO_LEN ? 0 : (i + 1);
		}
	}

	return 0;
}

static irqreturn_t mchp_gpon_interrupt_handler(int irq, void *dev_id)
{
	struct platform_device *pdev;
	struct mchp_gpon_dev *gpon_dev;
	int ploam_status;
	int dba_status;
	int omci_status;

	pdev = dev_id;
	gpon_dev = platform_get_drvdata(pdev);

	dba_status = gpon_dev->ops->get_dba_status(gpon_dev);

	if (dba_status) {
		gpon_dev->ops->disable_dba_intr(gpon_dev);
		gpon_dev->dba_status_0 = 0;
		if (gpon_dev->dba_running) {
			mchp_gpon_dba_si_set(gpon_dev);
			#if DBRU
			mchp_gpon_dba_dbru_get(gpon_dev);
			#endif
			/* Ping-pong: bits si_set just filled are read in the next cycle. */
			gpon_dev->dbru_fill ^= 1;
		}
		gpon_dev->ops->enable_dba_intr(gpon_dev);
	} else {
		gpon_dev->dba_status_0++;
	}

	ploam_status = gpon_dev->ops->get_ploam_status(gpon_dev);

	if (ploam_status) {
		pr_debug("Ploam status : %d , no status cnt : %u\n", ploam_status,
			 gpon_dev->ploam_status_0);
		gpon_dev->ploam_status_0 = 0;
	} else {
		gpon_dev->ploam_status_0++;
	}

	omci_status = gpon_dev->ops->get_omci_status(gpon_dev);

	if (omci_status) {
		pr_debug("omci status : %d , no status cnt : %u\n", omci_status,
			 gpon_dev->omci_status_0);
		gpon_dev->omci_status_0 = 0;
	} else {
		gpon_dev->omci_status_0++;
	}

	// Handle the interrupt
	if (ploam_status || omci_status) {
		gpon_dev->ops->disable_ploam_intr(gpon_dev);
		gpon_dev->ops->disable_omci_intr(gpon_dev);
		return IRQ_WAKE_THREAD;
	}

	return IRQ_HANDLED;
}

#define MAX_PROCESS_RX_PLOAM_MSG_COUNT 32

static irqreturn_t mchp_gpon_irq_thread(int irq, void *dev_id)
{
	struct platform_device *pdev;
	struct mchp_gpon_dev *gpon_dev;
	int rx_msg_status;
	u8 rx_ploam_msg[PLOAM_MSG_SIZE + PLOAM_MSG_TS_SIZE];
	u8 rx_omci_msg[OMCI_MSG_SIZE];
	u16 gem_id;
	u16 rx_ploam_count = 0;
	u16 rx_crc_fail_ploam_count = 0;
	u16 rx_omci_count = 0;
	u16 rx_crc_fail_omci_count = 0;

	pdev = dev_id;
	gpon_dev = platform_get_drvdata(pdev);

	do {
		rx_msg_status = gpon_dev->ops->recv_ploam_msg(gpon_dev, rx_ploam_msg);
		if (!rx_msg_status || (rx_msg_status == -EINVAL)) {
			ploam_fifo_add_msg(gpon_dev->pr, rx_ploam_msg);
			rx_ploam_count++;
			if (rx_msg_status == -EINVAL)
				rx_crc_fail_ploam_count++;
		}

	} while (!rx_msg_status && (rx_ploam_count < MAX_PROCESS_RX_PLOAM_MSG_COUNT));

	gpon_dev->stats.ploam_rx_count += rx_ploam_count;
	gpon_dev->stats.ploam_crc_errors += rx_crc_fail_ploam_count;

		pr_debug("PLOAM stats, rx_ploam_count : %d rx_crc_fail_ploam_count : %u\n",
			 rx_ploam_count, rx_crc_fail_ploam_count);

	pr_debug("IRQ thread Reading received ploam messages gpon_dev : %p rx_ploam_count : %u\n",
		 gpon_dev, rx_ploam_count);

	do {
		rx_msg_status = gpon_dev->ops->recv_omci_msg(gpon_dev, &gem_id, rx_omci_msg);
		if (!rx_msg_status) {
			pr_debug("Recv OMCI [%04x] :\n", gem_id);
			print_hex_dump_debug("                   ", DUMP_PREFIX_NONE, 16, 1,
					     rx_omci_msg, OMCI_MSG_SIZE, false);

			omci_fifo_add_msg(gpon_dev->omcir, gem_id, rx_omci_msg);
			rx_omci_count++;

		} else if (rx_msg_status == -ENOMSG) {
			pr_debug("No OMCI message available\n");
		} else if (rx_msg_status == -EFAULT) {
			rx_crc_fail_omci_count++;
			pr_warn("Corrupted OMCI message\n");
		}
	} while (rx_msg_status != -ENOMSG);

	gpon_dev->stats.omci_rx_count += rx_omci_count; // Count for properly received messages
	gpon_dev->stats.omci_rx_count += rx_crc_fail_omci_count; // Count for crc failed messages
	gpon_dev->stats.omci_crc_errors += rx_crc_fail_omci_count; // Count for crc failed messages

		pr_debug("OMCI stats, rx_omci_count : %d rx_crc_fail_omci_count : %u\n",
			 rx_omci_count, rx_crc_fail_omci_count);

	if (rx_ploam_count || rx_omci_count) {
		mutex_lock(&gpon_dev->rx_eventfd_ctx_mutex);
		if (gpon_dev->rx_eventfd_ctx)
			eventfd_signal(gpon_dev->rx_eventfd_ctx);
		mutex_unlock(&gpon_dev->rx_eventfd_ctx_mutex);
	}

	/* Enable Ploam Interrupt */
	gpon_dev->ops->enable_ploam_intr(gpon_dev);

	/* Enable OMCI Interrupt */
	gpon_dev->ops->enable_omci_intr(gpon_dev);

	return IRQ_HANDLED;
}

static void *alloc_contiguous_bytes(size_t num_bytes, struct page **p)
{
	int order;
	struct page *page;

	// Calculate order: smallest 2^order * PAGE_SIZE >= num_bytes
	size_t num_pages = (num_bytes + PAGE_SIZE - 1) / PAGE_SIZE;

	order = get_order(num_pages * PAGE_SIZE);

	*p = NULL;

	page = alloc_pages(GFP_KERNEL | __GFP_ZERO, order);
	if (!page)
		return NULL; // Allocation failed

	*p = page;
	return page_address(page); // Returns a virtual address
}

static void free_contiguous_bytes(void *addr, size_t num_bytes)
{
	int order;

	order = get_order((num_bytes + PAGE_SIZE - 1) / PAGE_SIZE * PAGE_SIZE);
	free_pages((unsigned long)addr, order);
}

static void mchp_gpon_dba_mem_free(void *data)
{
	struct mchp_gpon_dev *gpon_dev = data;

	if (gpon_dev->dba_mem_vmalloc)
		vfree(gpon_dev->da);
	else
		free_contiguous_bytes(gpon_dev->da, sizeof(struct mchp_gpon_dba_allocation));
	gpon_dev->da = NULL;
}

/* Allocate the DBA buffer as selected by the dba_mem module parameter. */
static int mchp_gpon_dba_mem_alloc(struct platform_device *pdev, struct mchp_gpon_dev *gpon_dev)
{
	size_t size = sizeof(struct mchp_gpon_dba_allocation);

	if (!strcmp(dba_mem, "vmalloc")) {
		gpon_dev->dba_mem_vmalloc = true;
		gpon_dev->da = vmalloc_user(PAGE_ALIGN(size));
	} else if (!strcmp(dba_mem, "alloc_pages")) {
		gpon_dev->dba_mem_vmalloc = false;
		gpon_dev->da = alloc_contiguous_bytes(size, &gpon_dev->da_page);
	} else {
		dev_err(&pdev->dev, "dba_mem=%s is not \"vmalloc\" or \"alloc_pages\"\n", dba_mem);
		return -EINVAL;
	}

	if (!gpon_dev->da) {
		dev_err(&pdev->dev, "DBA buffer allocation (%s) failed\n", dba_mem);
		return -ENOMEM;
	}
	return 0;
}

static int mchp_gpon_probe(struct platform_device *pdev)
{
	struct mchp_gpon_dev *gpon_dev;
	struct clk *apb, *us_xcvr_rxclk, *ds_xcvr_txclk;
	u32 alloc_size;
	int irq;
	int ret;
	u64 nodeaddr;

	dev_dbg(&pdev->dev, "mchp gpon probe\n");

	if (get_dt_node_addr(pdev, &nodeaddr) == -ENODEV)
		return -ENODEV;

	alloc_size = sizeof(struct mchp_gpon_dev);
	alloc_size += sizeof(struct mchp_gpon_config_cmd_resp);
	alloc_size += MAX_GPON_CONFIG_SIZE;

	gpon_dev = devm_kzalloc(&pdev->dev, alloc_size, GFP_KERNEL);
	if (!gpon_dev)
		return -ENOMEM;

	ret = mchp_gpon_dba_mem_alloc(pdev, gpon_dev);
	if (ret)
		return ret;
	ret = devm_add_action_or_reset(&pdev->dev, mchp_gpon_dba_mem_free, gpon_dev);
	if (ret)
		return ret;

	dev_dbg(&pdev->dev, "Created gpon_dev : %p\n", gpon_dev);
	gpon_dev->pdev = pdev;

	/* Select the backend ops table (axi) from the device tree
	 * "gpon_interface" property; probe fails if it is missing.
	 */
	gpon_dev->ops = mchp_gpon_select_ops(pdev);
	if (!gpon_dev->ops)
		return -EINVAL;
	dev_info(&pdev->dev, "using gpon backend: %s\n", gpon_dev->ops->name);

	gpon_dev->gpon_reg_base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(gpon_dev->gpon_reg_base))
		return PTR_ERR(gpon_dev->gpon_reg_base);

	gpon_dev->gpon_dev_id = nodeaddr;

	apb = devm_clk_get(&pdev->dev, "apb");
	if (IS_ERR(apb))
		return dev_err_probe(&pdev->dev, PTR_ERR(apb),
				     "could not get clock apb\n");
	us_xcvr_rxclk = devm_clk_get(&pdev->dev, "us-xcvr-rxclk");
	if (IS_ERR(us_xcvr_rxclk))
		return dev_err_probe(&pdev->dev, PTR_ERR(us_xcvr_rxclk),
				     "could not get clock us-xcvr-rxclk\n");
	ds_xcvr_txclk = devm_clk_get(&pdev->dev, "ds-xcvr-txclk");
	if (IS_ERR(ds_xcvr_txclk))
		return dev_err_probe(&pdev->dev, PTR_ERR(ds_xcvr_txclk),
				     "could not get clock ds-xcvr-txclk\n");

	ret = clk_prepare_enable(apb);
	if (ret)
		return dev_err_probe(&pdev->dev, ret,
				     "failed to enable clock apb\n");
	ret = clk_prepare_enable(us_xcvr_rxclk);
	if (ret) {
		clk_disable_unprepare(apb);
		return dev_err_probe(&pdev->dev, ret,
				     "failed to enable clock us-xcvr-rxclk\n");
	}
	ret = clk_prepare_enable(ds_xcvr_txclk);
	if (ret) {
		clk_disable_unprepare(us_xcvr_rxclk);
		clk_disable_unprepare(apb);
		return dev_err_probe(&pdev->dev, ret,
				     "failed to enable clock ds-xcvr-txclk\n");
	}

	/* Operating rate of the GPON device is the downstream XCVR Tx clock. */
	gpon_dev->core_clk_rate = clk_get_rate(ds_xcvr_txclk);

	dev_dbg(&gpon_dev->pdev->dev, "Clocks initialized successfully\n");

	mutex_init(&gpon_dev->gpon_dev_mutex);

	sprintf(gpon_dev->cdevname, "%s%llx", MCHP_GPON_CHARDEV_NAME, gpon_dev->gpon_dev_id);

	ret = mchp_gpon_cdevice_init(gpon_dev);
	if (ret) {
		ret = -EINVAL;
		goto err_clk;
	}

	platform_set_drvdata(pdev, gpon_dev);

	irq = platform_get_irq_byname(pdev, "gponirq");
	if (irq < 0) {
		dev_err(&pdev->dev, "Failed to get IRQ\n");
		ret = irq;
		goto err_cdev;
	}

	gpon_dev->irq = irq;
	ret = devm_request_threaded_irq(&pdev->dev, irq, mchp_gpon_interrupt_handler,
					mchp_gpon_irq_thread, 0, "gpon_device", pdev);
	if (ret) {
		dev_err(&pdev->dev, "Failed to request IRQ\n");
		goto err_cdev;
	}

	pr_info("gpon_dev : %p and irq : %d\n", gpon_dev, irq);

	gpon_dev->pr = ploam_fifo_alloc(PLOAM_FIFO_NUM_ELEMENTS);
	gpon_dev->omcir = omci_fifo_alloc(OMCI_FIFO_NUM_ELEMENTS);
	mutex_init(&gpon_dev->rx_eventfd_ctx_mutex);
	spin_lock_init(&gpon_dev->dbru_q.lock);
	if (IS_ERR(gpon_dev->rx_eventfd_ctx))
		pr_err("Failed to allocate eventfd context\n");

	pr_info("da : %p (dba_mem=%s)\n", gpon_dev->da, dba_mem);

	gpon_dev->ops->device_init(gpon_dev);
	return 0;

err_cdev:
	mchp_gpon_cdevice_exit(gpon_dev);
err_clk:
	clk_disable_unprepare(ds_xcvr_txclk);
	clk_disable_unprepare(us_xcvr_rxclk);
	clk_disable_unprepare(apb);
	return ret;
}

static void mchp_gpon_remove(struct platform_device *pdev)
{
	struct mchp_gpon_dev *gpon_dev = NULL;

	gpon_dev = platform_get_drvdata(pdev);

	gpon_dev->ops->disable_dba_intr(gpon_dev);
	gpon_dev->ops->disable_ploam_intr(gpon_dev);
	gpon_dev->ops->disable_omci_intr(gpon_dev);

	/* Free the IRQ now so it can't fire during the teardown below. */
	devm_free_irq(&pdev->dev, gpon_dev->irq, pdev);

	msleep(200);
	/* DBA buffer is released by the devm action (mchp_gpon_dba_mem_free) after remove(). */
	ploam_fifo_delete(gpon_dev->pr);
	dev_dbg(&gpon_dev->pdev->dev, "Removing gpon_dev : %p\n", gpon_dev);
	mchp_gpon_cdevice_exit(gpon_dev);
}

static const struct of_device_id mchp_gpon_match[] = {
	{ .compatible = "microchip,gponoltmac-rtl-v2" },
	{  }
};
MODULE_DEVICE_TABLE(of, mchp_gpon_match);

static struct platform_driver mchp_gpon_driver = {
	.probe   = mchp_gpon_probe,
	.remove  = mchp_gpon_remove,
	.driver  = {
		.name  =  MCHP_GPON_PDEV_DRV_NAME,
		.owner =  THIS_MODULE,
		.of_match_table = mchp_gpon_match,
	},
};

module_platform_driver(mchp_gpon_driver);

MODULE_AUTHOR("svc-fpga-sol <svc-fpga-sol@microchip.com>");
MODULE_DESCRIPTION("Microchip GPONOLTMAC driver");
MODULE_LICENSE("GPL");
