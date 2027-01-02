// SPDX-License-Identifier: GPL-2.0-only
/* Adapt the vendor's 8-byte SMSG packets to the mainline mailbox API. */
#include <linux/mailbox_client.h>
#include <linux/mailbox_controller.h>
#include <linux/platform_device.h>
#include <linux/of_platform.h>
#include <linux/slab.h>
#include <linux/sprd_mailbox.h>

struct sipc_endpoint {
	struct mbox_client client;
	struct mbox_chan *chan;
	struct platform_device *child;
	MBOX_FUNCALL rx;
	void *arg;
	atomic_t queued;
};
static struct sipc_endpoint endpoints[8];

static void sipc_receive(struct mbox_client *client, void *msg)
{
	struct sipc_endpoint *ep = container_of(client, struct sipc_endpoint, client);
	MBOX_FUNCALL rx = smp_load_acquire(&ep->rx);

	if (rx)
		rx(msg, ep->arg);
}

static void sipc_sent(struct mbox_client *client, void *msg, int result)
{
	struct sipc_endpoint *ep = container_of(client, struct sipc_endpoint, client);

	atomic_dec(&ep->queued);
	kfree(msg);
}

static void sipc_release(void *ptr)
{
	struct sipc_endpoint *ep = ptr;

	mbox_free_channel(ep->chan);
	if (ep->child)
		platform_device_unregister(ep->child);
	ep->chan = NULL;
	ep->rx = NULL;
}

int sipc_mbox_init(struct device *dev, struct device_node *node, u8 core)
{
	struct sipc_endpoint *ep;
	u32 sensor;
	int ret;
	struct platform_device_info info = {
		.parent = dev, .name = "uws6152-smsg", .id = core,
		.fwnode = of_fwnode_handle(node),
	};

	if (core >= ARRAY_SIZE(endpoints))
		return -EINVAL;
	ep = &endpoints[core];
	ep->child = platform_device_register_full(&info);
	if (IS_ERR(ep->child))
		return PTR_ERR(ep->child);
	ep->client.dev = &ep->child->dev;
	ep->client.rx_callback = sipc_receive;
	ep->client.tx_done = sipc_sent;
	ep->chan = mbox_request_channel(&ep->client, 0);
	if (IS_ERR(ep->chan)) {
		int err = PTR_ERR(ep->chan);

		ep->chan = NULL;
		platform_device_unregister(ep->child);
		return err;
	}
	ret = devm_add_action_or_reset(dev, sipc_release, ep);
	if (ret || of_property_read_u32_index(node, "sprd,dst", 2, &sensor))
		return ret;
	/* PM_SYS receives sensor notifications on a separate mailbox ID. */
	if (sensor >= ARRAY_SIZE(endpoints) || sensor >= ep->chan->mbox->num_chans)
		return -EINVAL;
	endpoints[sensor].client = ep->client;
	endpoints[sensor].chan = &ep->chan->mbox->chans[sensor];
	ret = mbox_bind_client(endpoints[sensor].chan, &endpoints[sensor].client);
	if (ret) {
		endpoints[sensor].chan = NULL;
		return ret;
	}
	return devm_add_action_or_reset(dev, sipc_release, &endpoints[sensor]);
}

int mbox_register_irq_handle(u8 id, MBOX_FUNCALL fn, void *arg)
{
	struct sipc_endpoint *ep = &endpoints[id];

	if (!ep->chan)
		return -ENODEV;
	ep->arg = arg;
	smp_store_release(&ep->rx, fn);
	return 0;
}

u32 mbox_core_fifo_full(int id)
{
	return atomic_read(&endpoints[id].queued) >= MBOX_TX_QUEUE_LEN;
}

int mbox_raw_sent(u8 id, u64 value)
{
	struct sipc_endpoint *ep = &endpoints[id];
	u64 *packet = kmemdup(&value, sizeof(value), GFP_ATOMIC);
	int ret;

	if (!packet)
		return -ENOMEM;
	atomic_inc(&ep->queued);
	ret = mbox_send_message(ep->chan, packet);
	if (ret < 0) {
		atomic_dec(&ep->queued);
		kfree(packet);
		return ret;
	}
	return 0;
}

void mbox_just_sent(u8 id, u64 value)
{
	mbox_raw_sent(id, value);
}
