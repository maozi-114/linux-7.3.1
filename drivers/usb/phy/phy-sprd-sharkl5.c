// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 USB2 PHY, based on Spreadtrum's 4.14 phy-sprd-sharkl5.c. */
#include <linux/delay.h>
#include <linux/extcon.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/usb/otg.h>
#include <linux/usb/phy.h>
#include <linux/workqueue.h>

/* Offsets and masks: vendor dt-bindings/soc/sprd,sharkl5-{regs,mask}.h. */
#define AON_EB1 0x0004
#define AON_RST1 0x0010
#define AON_CGM 0x0138
#define AON_TEST 0x0204
#define AON_CTRL 0x0208
#define ANA_CTL1 0x0058
#define ANA_PLL 0x005c
#define ANA_CTL2 0x0060
#define ANA_TRIM 0x0064
#define ANA_ISO 0x0070
#define ANA_SEL 0x0074
#define AON_ENABLE (BIT(12) | BIT(8))
#define AON_REFS (BIT(12) | BIT(10))
#define AON_RESET (BIT(9) | BIT(8))
#define AON_VBUS BIT(24)
#define AON_WIDTH BIT(30)
#define AON_IDDIG BIT(3)
#define ANA_WIDTH BIT(28)
#define ANA_VBUS BIT(16)
#define ANA_PD (BIT(4) | BIT(3))
#define ANA_PULLS (BIT(4) | BIT(3))
#define ANA_SEL_PULLS (BIT(2) | BIT(1))
#define ANA_RESERVED 0xffff
#define ANA_TUNE (0x06000000 | 0x01f80000 | 0x78)
#define ANA_TUNE_VALUE ((3 << 25) | (0x14 << 19) | (0xd << 3))

struct sharkl5_phy {
 struct usb_phy phy;
 struct regmap *aon, *ana;
 struct regulator *vdd;
 struct mutex lock;
 struct work_struct work;
 u32 voltage;
 bool powered;
};

static int sharkl5_vbus(struct sharkl5_phy *p, bool present)
{
 int ret;
 ret = regmap_update_bits(p->aon, AON_TEST, AON_VBUS, present ? AON_VBUS : 0);
 if (ret)
  return ret;
 ret = regmap_update_bits(p->ana, ANA_CTL1, ANA_VBUS, present ? ANA_VBUS : 0);
 if (ret) {
  regmap_update_bits(p->ana, ANA_CTL1, ANA_VBUS, 0);
  regmap_update_bits(p->aon, AON_TEST, AON_VBUS, 0);
 }
 return ret;
}

static void sharkl5_off(struct sharkl5_phy *p)
{
 sharkl5_vbus(p, false);
 regmap_update_bits(p->ana, ANA_PLL, ANA_PD, ANA_PD);
 regmap_update_bits(p->ana, ANA_ISO, BIT(0), BIT(0));
 regmap_update_bits(p->aon, AON_CGM, AON_REFS, 0);
 /* ANA_EB is shared, and the UTMI gate is managed by core_clk. */
 regulator_disable(p->vdd);
 p->powered = false;
}

static void sharkl5_update_vbus(struct work_struct *work)
{
 struct sharkl5_phy *p = container_of(work, struct sharkl5_phy, work);
 int state, ret;
 mutex_lock(&p->lock);
 if (p->powered) {
  state = p->phy.edev ? extcon_get_state(p->phy.edev, EXTCON_USB) : 0;
  ret = sharkl5_vbus(p, state > 0);
  if (ret || state < 0)
   dev_err(p->phy.dev, "VBUS update failed: %d\n", ret ? ret : state);
 }
 mutex_unlock(&p->lock);
}

static int sharkl5_notify(struct notifier_block *nb, unsigned long event, void *data)
{
 struct usb_phy *phy = container_of(nb, struct usb_phy, vbus_nb);
 struct sharkl5_phy *p = container_of(phy, struct sharkl5_phy, phy);
 schedule_work(&p->work);
 return NOTIFY_OK;
}

static int sharkl5_init(struct usb_phy *phy)
{
 struct sharkl5_phy *p = container_of(phy, struct sharkl5_phy, phy);
 int ret;
 mutex_lock(&p->lock);
 if (p->powered) { ret = 0; goto out; }
 ret = regulator_set_voltage(p->vdd, p->voltage, p->voltage);
 if (ret) goto out;
 ret = regulator_enable(p->vdd);
 if (ret) goto out;
#define UPDATE(map, reg, mask, val) do { ret = regmap_update_bits(map, reg, mask, val); if (ret) goto fail; } while (0)
 UPDATE(p->aon, AON_EB1, AON_ENABLE, AON_ENABLE);
 UPDATE(p->aon, AON_CGM, AON_REFS, AON_REFS);
 UPDATE(p->ana, ANA_ISO, BIT(0), 0);
 UPDATE(p->ana, ANA_PLL, ANA_PD, 0);
 UPDATE(p->aon, AON_TEST, AON_VBUS, 0);
 UPDATE(p->ana, ANA_CTL1, ANA_VBUS, 0);
 UPDATE(p->aon, AON_CTRL, AON_WIDTH | AON_IDDIG, AON_WIDTH | AON_IDDIG);
 UPDATE(p->ana, ANA_SEL, ANA_SEL_PULLS, ANA_SEL_PULLS);
 UPDATE(p->ana, ANA_CTL2, ANA_PULLS, 0);
 UPDATE(p->ana, ANA_CTL1, ANA_WIDTH | ANA_RESERVED, ANA_WIDTH);
 UPDATE(p->ana, ANA_TRIM, ANA_TUNE, ANA_TUNE_VALUE);
 UPDATE(p->aon, AON_RST1, AON_RESET, AON_RESET);
 usleep_range(20000, 30000);
 UPDATE(p->aon, AON_RST1, AON_RESET, 0);
#undef UPDATE
 p->powered = true;
 schedule_work(&p->work);
 goto out;
fail:
 regmap_update_bits(p->aon, AON_RST1, AON_RESET, 0);
 sharkl5_off(p);
out:
 mutex_unlock(&p->lock);
 return ret;
}

static void sharkl5_shutdown(struct usb_phy *phy)
{
 struct sharkl5_phy *p = container_of(phy, struct sharkl5_phy, phy);
 mutex_lock(&p->lock);
 if (p->powered) sharkl5_off(p);
 mutex_unlock(&p->lock);
}

static int sharkl5_probe(struct platform_device *pdev)
{
 struct device *dev = &pdev->dev;
 struct sharkl5_phy *p;
 struct usb_otg *otg;
 int ret;
 p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
 otg = devm_kzalloc(dev, sizeof(*otg), GFP_KERNEL);
 if (!p || !otg) return -ENOMEM;
 p->aon = syscon_regmap_lookup_by_phandle(dev->of_node, "sprd,syscon-enable");
 if (IS_ERR(p->aon)) return PTR_ERR(p->aon);
 p->ana = syscon_regmap_lookup_by_phandle(dev->of_node, "sprd,syscon-anag2");
 if (IS_ERR(p->ana)) return PTR_ERR(p->ana);
 p->vdd = devm_regulator_get(dev, "vdd");
 if (IS_ERR(p->vdd)) return PTR_ERR(p->vdd);
 ret = of_property_read_u32(dev->of_node, "sprd,vdd-voltage", &p->voltage);
 if (ret) return ret;
 mutex_init(&p->lock);
 INIT_WORK(&p->work, sharkl5_update_vbus);
 p->phy.dev = dev;
 p->phy.label = "sharkl5-usb2";
 p->phy.type = USB_PHY_TYPE_USB2;
 p->phy.otg = otg;
 p->phy.init = sharkl5_init;
 p->phy.shutdown = sharkl5_shutdown;
 p->phy.vbus_nb.notifier_call = sharkl5_notify;
 otg->usb_phy = &p->phy;
 platform_set_drvdata(pdev, p);
 ret = usb_add_phy_dev(&p->phy);
 if (ret) return ret;
 if (!p->phy.edev)
  dev_warn(dev, "no VBUS extcon; offline, board VBUS source required\n");
 return 0;
}

static void sharkl5_remove(struct platform_device *pdev)
{
 struct sharkl5_phy *p = platform_get_drvdata(pdev);
 usb_remove_phy(&p->phy);
 /* devm notifier must be removed before canceling queued work. */
 if (p->phy.edev)
  devm_extcon_unregister_notifier(&pdev->dev, p->phy.edev, EXTCON_USB, &p->phy.vbus_nb);
 cancel_work_sync(&p->work);
 sharkl5_shutdown(&p->phy);
}
static const struct of_device_id sharkl5_of_match[] = {
 { .compatible = "sprd,sharkl5-phy" }, { }
};
MODULE_DEVICE_TABLE(of, sharkl5_of_match);
static struct platform_driver sharkl5_driver = {
 .probe = sharkl5_probe, .remove = sharkl5_remove,
 .driver = { .name = "sharkl5-usb2-phy", .of_match_table = sharkl5_of_match },
};
module_platform_driver(sharkl5_driver);
MODULE_LICENSE("GPL");
