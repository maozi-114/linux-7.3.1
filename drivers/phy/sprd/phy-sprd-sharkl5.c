// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 DSI D-PHY. PPI and power sequence from vendor 4.14. */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/phy/phy.h>
#include <linux/platform_device.h>
#include "phy-sprd-sharkl5.h"

#define PHY_IF_CTRL 0x78
#define PHY_STATUS 0x9c
#define PHY_STOP_WAIT 0xa0
#define PHY_LANES 0xa4
#define PHY_TEST0 0xf0
#define PHY_TEST1 0xf4

struct sharkl5_phy {
	struct sharkl5_dphy pll;
	void __iomem *base;
	struct regmap *enable_map, *power_map;
	u32 enable_reg, enable_mask, power_reg, power_mask;
	u32 lanes;
	bool powered;
};

static void sharkl5_update(struct sharkl5_phy *p, u32 reg, u32 mask, u32 val)
{
	writel((readl(p->base + reg) & ~mask) | (val & mask), p->base + reg);
}

static int sharkl5_test_write(void *data, unsigned int reg, unsigned int val)
{
	struct sharkl5_phy *p = data;

	if (reg > 255 || val > 255)
		return -EINVAL;
	sharkl5_update(p, PHY_TEST1, BIT(16), BIT(16));
	sharkl5_update(p, PHY_TEST1, 0xff, reg);
	sharkl5_update(p, PHY_TEST0, BIT(1), BIT(1));
	sharkl5_update(p, PHY_TEST0, BIT(1), 0);
	sharkl5_update(p, PHY_TEST1, BIT(16), 0);
	sharkl5_update(p, PHY_TEST1, 0xff, val);
	sharkl5_update(p, PHY_TEST0, BIT(1), BIT(1));
	sharkl5_update(p, PHY_TEST0, BIT(1), 0);
	return 0;
}

static const struct regmap_bus sharkl5_test_bus = {
	.reg_write = sharkl5_test_write,
};
static const struct regmap_config sharkl5_test_config = {
	.reg_bits = 8, .val_bits = 8, .max_register = 255,
};

static int sharkl5_configure(struct phy *phy, union phy_configure_opts *opts)
{
	struct sharkl5_phy *p = phy_get_drvdata(phy);
	unsigned long rate = opts->mipi_dphy.hs_clk_rate;
	u32 lanes = opts->mipi_dphy.lanes;

	/* First board profile is 368 Mbps. Restrict unvalidated rates. */
	if (rate != 368000000 || lanes != 1)
		return -EINVAL;
	if (p->powered)
		return -EBUSY;
	p->pll.rate_khz = rate / 1000;
	p->lanes = lanes;
	return 0;
}

static int sharkl5_power_off(struct phy *phy)
{
	struct sharkl5_phy *p = phy_get_drvdata(phy);
	int ret, err;

	sharkl5_update(p, PHY_IF_CTRL, 7, 0);
	ret = regmap_update_bits(p->power_map, p->power_reg,
				 p->power_mask, p->power_mask);
	err = regmap_update_bits(p->enable_map, p->enable_reg,
				 p->enable_mask, 0);
	p->powered = false;
	return ret ? ret : err;
}

static int sharkl5_power_on(struct phy *phy)
{
	struct sharkl5_phy *p = phy_get_drvdata(phy);
	u32 status = 0;
	int ret;

	if (!p->pll.rate_khz)
		return -EINVAL;
	ret = regmap_update_bits(p->power_map, p->power_reg, p->power_mask, 0);
	if (ret)
		return ret;
	/* Required by SharkL5 to allow testclr to reset the PLL reliably. */
	udelay(100);
	ret = regmap_update_bits(p->enable_map, p->enable_reg,
				 p->enable_mask, p->enable_mask);
	if (ret)
		goto fail;
	sharkl5_update(p, PHY_IF_CTRL, 7, 0);
	sharkl5_update(p, PHY_TEST0, BIT(0), 0);
	sharkl5_update(p, PHY_TEST0, BIT(0), BIT(0));
	udelay(1);
	sharkl5_update(p, PHY_TEST0, BIT(0), 0);
	ret = sharkl5_dphy_pll_config(&p->pll);
	if (ret)
		goto fail;
	ret = sharkl5_dphy_timing_config(&p->pll);
	if (ret)
		goto fail;
	sharkl5_update(p, PHY_IF_CTRL, BIT(0), BIT(0));
	sharkl5_update(p, PHY_IF_CTRL, BIT(1), BIT(1));
	writel(0x1c, p->base + PHY_STOP_WAIT);
	sharkl5_update(p, PHY_IF_CTRL, BIT(2), BIT(2));
	writel(p->lanes - 1, p->base + PHY_LANES);
	ret = readl_poll_timeout(p->base + PHY_STATUS, status,
				status & BIT(1), 3, 150000);
	if (ret)
		goto fail;
	dev_info(&phy->dev, "display: PHY locked status=%#x rate=%u lanes=%u\n", status, p->pll.rate_khz, p->lanes);
	p->powered = true;
	return 0;
fail:
	dev_err(&phy->dev, "display: PHY power-on failed ret=%d status=%#x\n", ret, status);
	sharkl5_power_off(phy);
	return ret;
}

static const struct phy_ops sharkl5_phy_ops = {
	.configure = sharkl5_configure,
	.power_on = sharkl5_power_on,
	.power_off = sharkl5_power_off,
	.owner = THIS_MODULE,
};

static int sharkl5_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct sharkl5_phy *p;
	struct phy *phy;
	struct phy_provider *provider;
	struct resource *res;
	u32 args[2];

	p = devm_kzalloc(dev, sizeof(*p), GFP_KERNEL);
	if (!p)
		return -ENOMEM;
	/* PPI is embedded in the DSI host range, not a second owned range.
	 * The host must delegate all PHY_* and TEST_* accesses to this PHY.
	 */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res)
		return -EINVAL;
	p->base = devm_ioremap(dev, res->start, resource_size(res));
	if (!p->base)
		return -ENOMEM;
	p->enable_map = syscon_regmap_lookup_by_phandle_args(dev->of_node,
			"sprd,enable-syscon", 2, args);
	if (IS_ERR(p->enable_map))
		return PTR_ERR(p->enable_map);
	p->enable_reg = args[0];
	p->enable_mask = args[1];
	p->power_map = syscon_regmap_lookup_by_phandle_args(dev->of_node,
			"sprd,power-syscon", 2, args);
	if (IS_ERR(p->power_map))
		return PTR_ERR(p->power_map);
	p->power_reg = args[0];
	p->power_mask = args[1];
	p->pll.testmap = devm_regmap_init(dev, &sharkl5_test_bus, p,
					&sharkl5_test_config);
	if (IS_ERR(p->pll.testmap))
		return PTR_ERR(p->pll.testmap);
	phy = devm_phy_create(dev, NULL, &sharkl5_phy_ops);
	if (IS_ERR(phy))
		return PTR_ERR(phy);
	phy_set_drvdata(phy, p);
	provider = devm_of_phy_provider_register(dev, of_phy_simple_xlate);
	return PTR_ERR_OR_ZERO(provider);
}

static const struct of_device_id sharkl5_match[] = {
	{ .compatible = "sprd,sharkl5-dsi-phy" }, { }
};
MODULE_DEVICE_TABLE(of, sharkl5_match);
static struct platform_driver sharkl5_driver = {
	.probe = sharkl5_probe,
	.driver = { .name = "sharkl5-dsi-phy", .of_match_table = sharkl5_match },
};
module_platform_driver(sharkl5_driver);
MODULE_DESCRIPTION("SharkL5 Megacores DSI D-PHY");
MODULE_LICENSE("GPL");
