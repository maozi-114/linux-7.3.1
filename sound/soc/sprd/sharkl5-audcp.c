// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 AUDCP. Boot sequence and ABI from UNISOC sprd_audcp_boot.c.
 * Copyright (C) 2019 UNISOC Inc.
 */
#include <linux/io.h>
#include <linux/mailbox_client.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of_reserved_mem.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include "sharkl5-audcp.h"

#define AGDSP_BOOT_OK 0xbeee

struct audcp_msg {
	u16 command, channel;
	u32 param[4];
};

struct audcp_ring {
	struct audcp_msg tx[64], rx[64];
	u32 tx_read, tx_write, rx_read, rx_write;
};

struct audcp {
	struct regmap *pmu, *aon;
	struct mutex lock;
	struct {
		char name[32];
		u32 address, size;
	} info;
	struct mbox_client client;
	struct mbox_chan *chan;
	struct work_struct populate;
	struct completion reply;
	u32 cmd_addr, cmd_size, doorbell[2];
	u16 waiting;
	bool populated;
	struct audcp_ring __iomem *ring;
	spinlock_t rx_lock;
	bool active, ready;
	u8 __iomem *image, *shared;
	void __iomem *iram;
	u32 iram_size, shared_size, written;
};

static int audcp_notify(struct audcp *cp, u32 low, u32 high)
{
	int ret;

	cp->doorbell[0] = low;
	cp->doorbell[1] = high;
	ret = mbox_send_message(cp->chan, cp->doorbell);
	return ret < 0 ? ret : 0;
}

static int audcp_wake(struct audcp *cp)
{
	u32 status;
	int ret;

	ret = regmap_set_bits(cp->aon, 0x14c, BIT(5));
	if (ret)
		return ret;
	ret = audcp_notify(cp, 100, 0);
	if (ret)
		return ret;
	return regmap_read_poll_timeout(cp->pmu, 0xb8, status,
					!(status & GENMASK(31, 24)), 20, 100000);
}

static void audcp_populate(struct work_struct *work)
{
	struct audcp *cp = container_of(work, struct audcp, populate);
	struct device *dev = cp->client.dev;
	int ret;

	if (cp->populated)
		return;
	{
		guard(mutex)(&cp->lock);
		ret = audcp_wake(cp);
	}
	if (!ret)
		ret = devm_of_platform_populate(dev);
	if (ret)
		dev_err(dev, "audio domain bringup failed: %d\n", ret);
	else
		cp->populated = true;
}

int sharkl5_vbc_command(struct device *dev, u16 cmd, u32 id, u32 stream,
			 const void *payload, size_t len)
{
	struct audcp *cp = dev_get_drvdata(dev);
	struct audcp_ring __iomem *ring = cp->ring;
	struct audcp_msg msg = { .command = cmd, .param = { id, stream, 1, 0 } };
	u32 wr;
	int ret;

	guard(mutex)(&cp->lock);
	if (!READ_ONCE(cp->ready))
		return -EHOSTDOWN;
	if (len > cp->cmd_size)
		return -EMSGSIZE;
	if (payload) {
		ret = audcp_wake(cp);
		if (ret)
			return ret;
		memcpy_toio(cp->shared, payload, len);
		msg.param[2] = cp->cmd_addr;
	}
	wr = readl(&ring->tx_write);
	if (wr - readl(&ring->tx_read) >= ARRAY_SIZE(ring->tx))
		return -EBUSY;
	if (payload) {
		reinit_completion(&cp->reply);
		WRITE_ONCE(cp->waiting, cmd);
	}
	memcpy_toio(&ring->tx[wr % ARRAY_SIZE(ring->tx)], &msg, sizeof(msg));
	writel(wr + 1, &ring->tx_write);
	ret = audcp_notify(cp, 0, (u32)cmd << 16);
	if (!ret && payload && !wait_for_completion_timeout(&cp->reply, HZ))
		ret = -ETIMEDOUT;
	WRITE_ONCE(cp->waiting, 0);
	if (ret)
		dev_err(dev, "VBC cmd %u stream %u: %d, tx %u/%u rx %u/%u\n",
			cmd, stream, ret, readl(&ring->tx_read), readl(&ring->tx_write),
			readl(&ring->rx_read), readl(&ring->rx_write));
	return ret;
}

static void audcp_receive(struct mbox_client *client, void *data)
{
	struct audcp *cp = container_of(client, struct audcp, client);
	struct audcp_ring __iomem *ring = cp->ring;
	struct audcp_msg msg;
	u32 rd, wr;

	guard(spinlock_irqsave)(&cp->rx_lock);
	if (!cp->active)
		return;
	rd = readl(&ring->rx_read);
	wr = readl(&ring->rx_write);
	if (wr - rd > ARRAY_SIZE(ring->rx))
		rd = wr - ARRAY_SIZE(ring->rx);
	while (rd != wr) {
		memcpy_fromio(&msg, &ring->rx[rd % ARRAY_SIZE(ring->rx)], sizeof(msg));
		if (msg.command == AGDSP_BOOT_OK && msg.channel == AGDSP_BOOT_OK &&
		    msg.param[0] == AGDSP_BOOT_OK) {
			WRITE_ONCE(cp->ready, true);
			dev_info(client->dev, "AGDSP boot acknowledged\n");
			schedule_work(&cp->populate);
		} else if (!msg.channel && msg.command && msg.command == READ_ONCE(cp->waiting)) {
			complete(&cp->reply);
		}
		writel(++rd, &ring->rx_read);
	}
}

static void audcp_free_channel(void *data)
{
	mbox_free_channel(data);
}

static ssize_t ready_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct audcp *cp = dev_get_drvdata(dev);

	return sysfs_emit(buf, "%u\n", READ_ONCE(cp->ready));
}
static DEVICE_ATTR_RO(ready);

static int audcp_power(struct audcp *cp, bool start)
{
	const struct {
		struct regmap *map;
		u32 reg, mask, value;
	} seq[] = {
		{ cp->pmu, 0x7a4, 0xff, 0 },
		{ cp->pmu, 0xb0, BIT(10), start ? BIT(10) : 0 },
		{ cp->pmu, 0xb0, BIT(9), start ? BIT(9) : 0 },
		{ cp->pmu, 0x60, BIT(25), 0 }, /* system force shutdown */
		{ cp->pmu, 0x5c, BIT(24), 0 }, /* core auto shutdown */
		{ cp->pmu, 0xcc, BIT(19), 0 }, /* force deep sleep */
		{ cp->aon, 0x78, 0xffff, 0x9620 },
		{ cp->aon, 0x140, U32_MAX, (cp->info.address + 0x80) >> 1 },
		{ cp->aon, 0x144, 1, 1 },
		{ cp->pmu, 0xb0, BIT(10), 0 },
		{ cp->pmu, 0xb0, BIT(9), 0 },
	}, off[] = {
		{ cp->pmu, 0xcc, BIT(19), BIT(19) },
		{ cp->pmu, 0x60, BIT(25), BIT(25) },
		{ cp->pmu, 0x5c, BIT(24), BIT(24) },
		{ cp->pmu, 0xb0, BIT(10), BIT(10) },
		{ cp->pmu, 0xb0, BIT(9), BIT(9) },
	};
	int i, ret;

	for (i = 0; i < (start ? ARRAY_SIZE(seq) : 3); i++) {
		ret = regmap_update_bits(seq[i].map, seq[i].reg, seq[i].mask, seq[i].value);
		if (ret)
			return ret;
	}
	if (!start) {
		for (i = 0; i < ARRAY_SIZE(off); i++) {
			ret = regmap_update_bits(off[i].map, off[i].reg, off[i].mask, off[i].value);
			if (ret)
				return ret;
		}
	}
	return 0;
}

static ssize_t ldinfo_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct audcp *cp = dev_get_drvdata(dev);

	memcpy(buf, &cp->info, sizeof(cp->info));
	return sizeof(cp->info);
}
static DEVICE_ATTR_RO(ldinfo);

static ssize_t status_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct audcp *cp = dev_get_drvdata(dev);
	u32 status[3];
	int ret;

	guard(mutex)(&cp->lock);
	ret = regmap_read(cp->pmu, 0x10c, &status[0]);
	if (!ret)
		ret = regmap_read(cp->pmu, 0xb8, &status[1]);
	if (!ret)
		ret = regmap_read(cp->pmu, 0xd4, &status[2]);
	if (ret)
		return ret;
	status[0] &= 0xff;
	status[1] >>= 24;
	status[2] = (status[2] >> 12) & 0xf;
	memcpy(buf, status, sizeof(status));
	return sizeof(status);
}
static DEVICE_ATTR_RO(status);

static ssize_t stop_store(struct device *dev, struct device_attribute *attr,
			  const char *buf, size_t count)
{
	struct audcp *cp = dev_get_drvdata(dev);
	int ret;

	guard(mutex)(&cp->lock);
	scoped_guard(spinlock_irqsave, &cp->rx_lock) {
		cp->active = false;
		WRITE_ONCE(cp->ready, false);
	}
	ret = audcp_power(cp, false);
	if (ret)
		return ret;
	cp->written = 0;
	return count;
}
static DEVICE_ATTR_WO(stop);

static ssize_t agdsp_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct audcp *cp = dev_get_drvdata(dev);

	guard(mutex)(&cp->lock);
	if (count > cp->info.size - cp->written)
		return -EFBIG;
	memcpy_toio(cp->image + cp->written, buf, count);
	wmb();
	cp->written += count;
	return count;
}
static DEVICE_ATTR_WO(agdsp);

static ssize_t start_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct audcp *cp = dev_get_drvdata(dev);
	int ret;

	guard(mutex)(&cp->lock);
	if (cp->written != cp->info.size)
		return -ENODATA;
	memset_io(cp->iram, 0, cp->iram_size);
	scoped_guard(spinlock_irqsave, &cp->rx_lock) {
		memset_io(cp->shared, 0, cp->shared_size);
		wmb();
		WRITE_ONCE(cp->ready, false);
		cp->active = true;
	}
	ret = audcp_power(cp, true);
	if (ret)
		return ret;
	dev_info(dev, "released AUDCP reset, vector %#x\n", (cp->info.address + 0x80) >> 1);
	return count;
}
static DEVICE_ATTR_WO(start);

static struct attribute *audcp_attrs[] = {
	&dev_attr_ldinfo.attr, &dev_attr_status.attr, &dev_attr_stop.attr,
	&dev_attr_agdsp.attr, &dev_attr_start.attr, &dev_attr_ready.attr, NULL,
};
ATTRIBUTE_GROUPS(audcp);

static int audcp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct resource image, audio;
	struct mbox_chan *chan;
	u32 iram[2], cmd[2], msg[2];
	struct audcp *cp;
	int ret;

	cp = devm_kzalloc(dev, sizeof(*cp), GFP_KERNEL);
	if (!cp)
		return -ENOMEM;
	mutex_init(&cp->lock);
	cp->pmu = syscon_regmap_lookup_by_phandle(np, "sprd,pmu");
	if (IS_ERR(cp->pmu))
		return dev_err_probe(dev, PTR_ERR(cp->pmu), "PMU syscon\n");
	cp->aon = syscon_regmap_lookup_by_phandle(np, "sprd,aon");
	if (IS_ERR(cp->aon))
		return dev_err_probe(dev, PTR_ERR(cp->aon), "AON syscon\n");
	ret = of_reserved_mem_region_to_resource(np, 0, &image);
	if (ret)
		return ret;
	ret = of_reserved_mem_region_to_resource(np, 1, &audio);
	if (ret)
		return ret;
	if (of_property_read_u32_array(np, "sprd,audcp-aon-iram", iram, 2) ||
	    of_property_read_u32_array(np, "sprd,cmdaddr", cmd, 2) ||
	    of_property_read_u32_array(np, "sprd,smsg-addr", msg, 2))
		return -EINVAL;
	if (cmd[0] < audio.start || (u64)cmd[0] + cmd[1] != msg[0] ||
	    (u64)msg[0] + msg[1] > audio.end + 1)
		return -ERANGE;
	cp->iram_size = iram[1];
	cp->iram = devm_ioremap(dev, iram[0], cp->iram_size);
	if (!cp->iram)
		return -ENOMEM;
	strscpy(cp->info.name, "agdsp");
	cp->info.address = image.start;
	cp->info.size = resource_size(&image);
	cp->image = devm_ioremap_wc(dev, image.start, cp->info.size);
	if (!cp->image)
		return -ENOMEM;
	if (msg[1] != sizeof(struct audcp_ring))
		return -EINVAL;
	cp->cmd_addr = cmd[0];
	cp->cmd_size = cmd[1];
	cp->shared_size = cmd[1] + msg[1];
	cp->shared = devm_ioremap_wc(dev, cmd[0], cp->shared_size);
	if (!cp->shared)
		return -ENOMEM;
	cp->ring = (struct audcp_ring __iomem *)(cp->shared + cmd[1]);
	spin_lock_init(&cp->rx_lock);
	init_completion(&cp->reply);
	INIT_WORK(&cp->populate, audcp_populate);
	cp->client.tx_block = true;
	cp->client.tx_tout = 200;
	cp->client.dev = dev;
	cp->client.rx_callback = audcp_receive;
	chan = mbox_request_channel(&cp->client, 0);
	if (IS_ERR(chan))
		return dev_err_probe(dev, PTR_ERR(chan), "AUDCP mailbox\n");
	cp->chan = chan;
	ret = devm_add_action_or_reset(dev, audcp_free_channel, chan);
	if (ret)
		return ret;
	platform_set_drvdata(pdev, cp);
	return 0;
}

static const struct of_device_id audcp_match[] = {
	{ .compatible = "sprd,sharkl5-audcp-boot" },
	{}
};
MODULE_DEVICE_TABLE(of, audcp_match);

static struct platform_driver audcp_driver = {
	.probe = audcp_probe,
	.driver = {
		.name = "sharkl5-audcp",
		.suppress_bind_attrs = true,
		.of_match_table = audcp_match,
		.dev_groups = audcp_groups,
	},
};
module_platform_driver(audcp_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("SharkL5 audio DSP boot controller");
