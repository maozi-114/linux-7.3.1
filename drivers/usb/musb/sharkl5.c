// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 peripheral glue, based on vendor musb_sprd.c and sprd_musbhsdma.c. */
#include <linux/dma-mapping.h>
#include <linux/iopoll.h>
#include <linux/clk.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/usb/phy.h>
#include "musb_core.h"

struct sharkl5_glue {
 struct platform_device *musb;
 struct clk *clk;
 struct usb_phy *phy;
};
#define EP(n) MUSB_EP_FIFO_SINGLE(n, FIFO_TX, 512), MUSB_EP_FIFO_SINGLE(n, FIFO_RX, 512)
#define EPD(n) MUSB_EP_FIFO_DOUBLE(n, FIFO_TX, 512), MUSB_EP_FIFO_SINGLE(n, FIFO_RX, 512)
static const struct musb_fifo_cfg sharkl5_fifo[] = {
 EPD(1), EPD(2), EPD(3), EP(4), EP(5), EP(6), EP(7), EP(8),
 EP(9), EP(10), EP(11), EP(12), EP(13), EP(14), EP(15),
};
static const struct musb_hdrc_config sharkl5_config = {
 .fifo_cfg = sharkl5_fifo, .fifo_cfg_size = ARRAY_SIZE(sharkl5_fifo),
 .dyn_fifo = true, .num_eps = 16, .ram_bits = 13,
};
/* UWS6152 V3, single linked list. RX channels 16..30 map to EP1..15. */
#define SPRD_DMA_PENDING 0x100c
#define SPRD_DMA_WAIT 0x1004
#define SPRD_CH(n) (0x1c00 + ((n) - 1) * 0x20)
#define CH_PAUSE 0x00
#define CH_CFG 0x04
#define CH_INTR 0x08
#define CH_LEN 0x10
#define CH_LIST 0x14
#define CH_HIGH 0x18
#define CH_ACK GENMASK(28, 24)
#define CH_RX_ENABLE (BIT(2) | BIT(4) | BIT(5))
#define RX_BITS (MUSB_RXCSR_DMAENAB | MUSB_RXCSR_DMAMODE | MUSB_RXCSR_AUTOCLEAR)

struct shark_node {
 __le32 addr;
 __le16 fragment, length;
 __le32 flags, reserved;
};
struct shark_rx {
 struct dma_channel ch;
 struct musb_hw_ep *ep;
 void __iomem *regs;
 struct shark_node *node;
 dma_addr_t list;
 u32 length;
};
struct shark_dma {
 struct dma_controller ctl;
 struct shark_rx rx[15];
};

static struct dma_channel *shark_alloc(struct dma_controller *ctl,
                                      struct musb_hw_ep *ep, u8 tx)
{
 struct shark_dma *d = container_of(ctl, struct shark_dma, ctl);
 struct shark_rx *rx;

 if (tx || !ep->epnum)
  return NULL;
 rx = &d->rx[ep->epnum - 1];
 rx->ep = ep;
 rx->regs = ctl->musb->mregs + SPRD_CH(ep->epnum + 15);
 rx->ch.private_data = rx;
 rx->ch.max_len = 0xfffc;
 rx->ch.status = MUSB_DMA_STATUS_FREE;
 musb_writel(ctl->musb->mregs, SPRD_DMA_WAIT, 8);
 return &rx->ch;
}

static int shark_program(struct dma_channel *ch, u16 packet, u8 mode,
                         dma_addr_t addr, u32 len)
{
 struct shark_rx *rx = ch->private_data;
 struct shark_node *n = rx->node;
 u16 csr;

 if (!len || len > ch->max_len || ((addr ^ (addr + len - 1)) >> 28))
  return 0; /* Generic PIO fallback for transfers spanning V3 nodes. */
 n->addr = cpu_to_le32(lower_32_bits(addr));
 n->fragment = cpu_to_le16(32);
 n->length = cpu_to_le16(len);
 n->flags = cpu_to_le32(BIT(0) | BIT(2) | (upper_32_bits(addr) << 8));
 n->reserved = 0;
 rx->length = len;
 ch->actual_len = 0;
 ch->status = MUSB_DMA_STATUS_BUSY;
 wmb();
 csr = musb_readw(rx->ep->regs, MUSB_RXCSR);
 musb_writew(rx->ep->regs, MUSB_RXCSR, csr | RX_BITS | MUSB_RXCSR_P_WZC_BITS);
 musb_writel(rx->regs, CH_INTR, CH_ACK | CH_RX_ENABLE);
 musb_writel(rx->regs, CH_LIST, lower_32_bits(rx->list));
 musb_writel(rx->regs, CH_HIGH, upper_32_bits(rx->list) << 4);
 musb_writel(rx->regs, CH_CFG, musb_readl(rx->regs, CH_CFG) | BIT(0));
 return 1;
}

static void shark_rx_off(struct shark_rx *rx)
{
 u16 csr = musb_readw(rx->ep->regs, MUSB_RXCSR);
 musb_writew(rx->ep->regs, MUSB_RXCSR, (csr & ~RX_BITS) | MUSB_RXCSR_P_WZC_BITS);
}

static int shark_abort(struct dma_channel *ch)
{
 struct shark_rx *rx = ch->private_data;
 u32 val;

 if (ch->status == MUSB_DMA_STATUS_BUSY) {
  musb_writel(rx->regs, CH_PAUSE, BIT(15));
  shark_rx_off(rx);
  if (readl_poll_timeout_atomic(rx->regs + CH_INTR, val, val & BIT(21), 1, 1000))
   dev_warn_ratelimited(rx->ep->musb->controller, "RX DMA clear timeout ep%u\n", rx->ep->epnum);
  musb_writel(rx->regs, CH_CFG, 0);
  musb_writel(rx->regs, CH_PAUSE, 0);
  musb_writel(rx->regs, CH_INTR, CH_ACK);
  musb_writel(rx->regs, CH_LIST, 0);
  readl(rx->regs + CH_CFG);
 }
 ch->status = MUSB_DMA_STATUS_FREE;
 return 0;
}

static void shark_release(struct dma_channel *ch)
{
 shark_abort(ch);
 ch->status = MUSB_DMA_STATUS_UNKNOWN;
}

static struct dma_controller *shark_dma_init(struct musb *m, void __iomem *base)
{
 struct shark_dma *d;
 struct shark_node *nodes;
 dma_addr_t phys;
 int i;

 d = devm_kzalloc(m->controller, sizeof(*d), GFP_KERNEL);
 if (!d)
  return ERR_PTR(-ENOMEM);
 nodes = dmam_alloc_coherent(m->controller, sizeof(*nodes) * 15, &phys, GFP_KERNEL);
 if (!nodes)
  return ERR_PTR(-ENOMEM);
 for (i = 0; i < 15; i++) {
  d->rx[i].node = nodes + i;
  d->rx[i].list = phys + i * sizeof(*nodes);
 }
 d->ctl.musb = m;
 d->ctl.channel_alloc = shark_alloc;
 d->ctl.channel_program = shark_program;
 d->ctl.channel_abort = shark_abort;
 d->ctl.channel_release = shark_release;
 dev_info(m->controller, "SharkL5 V3 RX DMA ready\n");
 return &d->ctl;
}

static void shark_dma_exit(struct dma_controller *ctl)
{
 struct shark_dma *d = container_of(ctl, struct shark_dma, ctl);
 int i;
 for (i = 0; i < 15; i++)
  if (d->rx[i].ch.status == MUSB_DMA_STATUS_BUSY)
   shark_abort(&d->rx[i].ch);
}

static void shark_complete(struct musb *m, int epnum)
{
 struct musb_ep *ep = &m->endpoints[epnum].ep_out;
 struct musb_request *req;
 struct shark_rx *rx;
 void __iomem *regs = m->mregs + SPRD_CH(epnum + 15);
 u32 intr = musb_readl(regs, CH_INTR);
 u32 remain;

 musb_writel(regs, CH_INTR, CH_ACK);
 if (!(intr & BIT(18)) || dma_channel_status(ep->dma) != MUSB_DMA_STATUS_BUSY)
  return;
 rx = ep->dma->private_data;
 remain = musb_readl(regs, CH_LEN) >> 16;
 shark_rx_off(rx);
 rx->ch.status = MUSB_DMA_STATUS_FREE;
 req = next_request(ep);
 if (!req)
  return;
 rx->ch.actual_len = rx->length - min(remain, rx->length);
 req->request.actual += rx->ch.actual_len;
 musb_g_giveback(ep, &req->request, remain > rx->length ? -EIO : 0);
 if (ep->desc && next_request(ep) && dma_channel_status(ep->dma) == MUSB_DMA_STATUS_FREE)
  musb_ep_restart(m, next_request(ep));
}

static irqreturn_t sharkl5_irq(int irq, void *data)
{
 struct musb *musb = data;
 irqreturn_t ret = IRQ_NONE;
 unsigned long flags;
 u32 pending;
 spin_lock_irqsave(&musb->lock, flags);
 pending = musb_readl(musb->mregs, SPRD_DMA_PENDING) & GENMASK(29, 15);
 musb->int_usb = musb_readb(musb->mregs, MUSB_INTRUSBE);
 musb->int_usb &= musb_readb(musb->mregs, MUSB_INTRUSB);
 musb->int_tx = musb_readw(musb->mregs, MUSB_INTRTXE);
 musb->int_tx &= musb_readw(musb->mregs, MUSB_INTRTX);
 musb->int_rx = musb_readw(musb->mregs, MUSB_INTRRXE);
 musb->int_rx &= musb_readw(musb->mregs, MUSB_INTRRX);
 if (musb->int_usb || musb->int_tx || musb->int_rx)
  ret = musb_interrupt(musb);
 while (pending) {
  int bit = __ffs(pending);
  pending &= ~BIT(bit);
  shark_complete(musb, bit - 14);
  ret = IRQ_HANDLED;
 }
 spin_unlock_irqrestore(&musb->lock, flags);
 return ret;
}
static int sharkl5_init(struct musb *musb)
{
 struct sharkl5_glue *glue = dev_get_drvdata(musb->controller->parent);
 musb->xceiv = glue->phy;
 musb->isr = sharkl5_irq;
 return 0;
}
static int sharkl5_exit(struct musb *musb) { return 0; }
static void sharkl5_enable(struct musb *musb)
{
 u8 power = musb_readb(musb->mregs, MUSB_POWER);

 /* Same peripheral connection decision as 4.14.98 sprd_musb_enable(). */
 if (musb->gadget_driver && !is_host_active(musb))
  power |= MUSB_POWER_SOFTCONN;
 else
  power &= ~MUSB_POWER_SOFTCONN;
 musb_writeb(musb->mregs, MUSB_POWER, power);
}
static void sharkl5_disable(struct musb *musb)
{
 musb_writeb(musb->mregs, MUSB_TESTMODE, 0);
}
static const struct musb_platform_ops sharkl5_ops = {
 .quirks = MUSB_REINIT_FIFO | MUSB_RX_RESTART_DRAIN | MUSB_DMA_SHARKL5_RX,
 .dma_init = shark_dma_init, .dma_exit = shark_dma_exit,
 .init = sharkl5_init, .exit = sharkl5_exit,
 .enable = sharkl5_enable, .disable = sharkl5_disable,
};
static int sharkl5_probe(struct platform_device *pdev)
{
 struct device *dev = &pdev->dev;
 struct sharkl5_glue *glue;
 struct musb_hdrc_platform_data pdata = {
  .mode = USB_DR_MODE_PERIPHERAL, .config = &sharkl5_config,
  .platform_ops = &sharkl5_ops,
 };
 struct platform_device_info info = {
  .name = "musb-hdrc", .id = PLATFORM_DEVID_AUTO,
  .dma_mask = DMA_BIT_MASK(32),
  .parent = dev, .res = pdev->resource, .num_res = pdev->num_resources,
  .fwnode = of_fwnode_handle(dev->of_node), .of_node_reused = true,
  .data = &pdata, .size_data = sizeof(pdata),
 };
 int ret;
 glue = devm_kzalloc(dev, sizeof(*glue), GFP_KERNEL);
 if (!glue) return -ENOMEM;
 glue->clk = devm_clk_get(dev, "core_clk");
 if (IS_ERR(glue->clk)) return PTR_ERR(glue->clk);
 glue->phy = devm_usb_get_phy_by_phandle(dev, "usb-phy", 0);
 if (IS_ERR(glue->phy)) return PTR_ERR(glue->phy);
 ret = clk_prepare_enable(glue->clk);
 if (ret) return ret;
 platform_set_drvdata(pdev, glue);
 glue->musb = platform_device_register_full(&info);
 if (IS_ERR(glue->musb)) {
  ret = PTR_ERR(glue->musb);
  clk_disable_unprepare(glue->clk);
  return ret;
 }
 return 0;
}
static void sharkl5_remove(struct platform_device *pdev)
{
 struct sharkl5_glue *glue = platform_get_drvdata(pdev);
 platform_device_unregister(glue->musb);
 clk_disable_unprepare(glue->clk);
}
static const struct of_device_id sharkl5_match[] = {
 { .compatible = "sprd,sharkl5-musb" }, { }
};
MODULE_DEVICE_TABLE(of, sharkl5_match);
static struct platform_driver sharkl5_driver = {
 .probe = sharkl5_probe, .remove = sharkl5_remove,
 .driver = { .name = "sharkl5-musb", .of_match_table = sharkl5_match },
};
module_platform_driver(sharkl5_driver);
MODULE_LICENSE("GPL");
