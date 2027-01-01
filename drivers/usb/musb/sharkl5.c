// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 peripheral PIO glue, based on vendor musb_sprd.c. */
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
static irqreturn_t sharkl5_irq(int irq, void *data)
{
 struct musb *musb = data;
 irqreturn_t ret = IRQ_NONE;
 unsigned long flags;
 spin_lock_irqsave(&musb->lock, flags);
 musb->int_usb = musb_readb(musb->mregs, MUSB_INTRUSBE);
 musb->int_usb &= musb_readb(musb->mregs, MUSB_INTRUSB);
 musb->int_tx = musb_readw(musb->mregs, MUSB_INTRTXE);
 musb->int_tx &= musb_readw(musb->mregs, MUSB_INTRTX);
 musb->int_rx = musb_readw(musb->mregs, MUSB_INTRRXE);
 musb->int_rx &= musb_readw(musb->mregs, MUSB_INTRRX);
 if (musb->int_usb || musb->int_tx || musb->int_rx)
  ret = musb_interrupt(musb);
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
static void sharkl5_read_fifo(struct musb_hw_ep *ep, u16 len, u8 *buffer)
{
 /* Use the byte-access FIFO path already supported by the vendor core.
  * Bulk PIO currently reports RXCOUNT correctly but wide FIFO reads return
  * zero data. Do not change the request size or consume extra FIFO bytes.
  */
 ioread8_rep(ep->fifo, buffer, len);
}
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
 .quirks = MUSB_REINIT_FIFO,
 .init = sharkl5_init, .exit = sharkl5_exit,
 .enable = sharkl5_enable, .disable = sharkl5_disable,
 .read_fifo = sharkl5_read_fifo,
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
