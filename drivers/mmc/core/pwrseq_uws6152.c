// SPDX-License-Identifier: GPL-2.0-only
/* UWS6152 external UMW2652: 4.14.98 chip_power_on() before SDIO scan. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/mmc/host.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/spi/spi.h>
#include "pwrseq.h"

struct wcn_seq {
	struct mmc_pwrseq seq;
	struct gpio_desc *enable, *reset;
	struct regulator_bulk_data rails[3];
	struct clk_bulk_data clocks[2];
	struct regmap *pmic;
	unsigned int enabled;
};

static void wcn_off(struct wcn_seq *w)
{
	if (!w->enabled)
		return;
	regmap_clear_bits(w->pmic, 0x1acc, BIT(2));
	regmap_clear_bits(w->pmic, 0x1ac8, BIT(12));
	gpiod_set_value_cansleep(w->reset, 1);
	gpiod_set_value_cansleep(w->enable, 0);
	clk_bulk_disable_unprepare(2, w->clocks);
	while (w->enabled)
		regulator_disable(w->rails[--w->enabled].consumer);
}

static void wcn_power_off(struct mmc_host *host)
{
	wcn_off(container_of(host->pwrseq, struct wcn_seq, seq));
}

static void wcn_power_on(struct mmc_host *host)
{
	struct wcn_seq *w = container_of(host->pwrseq, struct wcn_seq, seq);
	int ret;

	if (w->enabled)
		return;
	ret = regmap_clear_bits(w->pmic, 0x1a4c, BIT(0));
	if (ret)
		goto fail;
	usleep_range(1000, 2000);
	ret = regulator_enable(w->rails[0].consumer);
	if (ret)
		goto fail;
	ret = clk_bulk_prepare_enable(2, w->clocks);
	if (ret) {
		regulator_disable(w->rails[0].consumer);
		goto fail;
	}
	w->enabled = 1;
	usleep_range(1000, 1500);
	gpiod_set_value_cansleep(w->enable, 1);
	usleep_range(5000, 6000);
	gpiod_set_value_cansleep(w->reset, 0);
	usleep_range(4000, 5000);
	ret = regulator_enable(w->rails[1].consumer);
	if (ret)
		goto fail;
	w->enabled++;
	ret = regmap_set_bits(w->pmic, 0x1ac8, BIT(12));
	if (ret)
		goto fail;
	usleep_range(5000, 6000);
	ret = regulator_enable(w->rails[2].consumer);
	if (ret)
		goto fail;
	w->enabled++;
	ret = regmap_set_bits(w->pmic, 0x1acc, BIT(2));
	if (ret)
		goto fail;
	msleep(20);
	return;
fail:
	dev_err(w->seq.dev, "UMW2652 power stage %u: %d\n", w->enabled, ret);
	wcn_off(w);
}

static const struct mmc_pwrseq_ops wcn_ops = {
	.pre_power_on = wcn_power_on,
	.power_off = wcn_power_off,
};

static int wcn_probe(struct platform_device *pdev)
{
	static const int uv[] = { 1800000, 1200000, 3300000 };
	struct device *dev = &pdev->dev, *pmic;
	struct device_node *np;
	struct wcn_seq *w;
	int i, ret;

	w = devm_kzalloc(dev, sizeof(*w), GFP_KERNEL);
	if (!w)
		return -ENOMEM;
	np = of_parse_phandle(dev->of_node, "sprd,pmic", 0);
	if (!np)
		return -EINVAL;
	pmic = bus_find_device_by_of_node(&spi_bus_type, np);
	of_node_put(np);
	if (!pmic)
		return -EPROBE_DEFER;
	w->pmic = dev_get_regmap(pmic, NULL);
	put_device(pmic);
	if (!w->pmic)
		return -EPROBE_DEFER;
	w->rails[0].supply = "dcxo18";
	w->rails[1].supply = "avdd12";
	w->rails[2].supply = "avdd33";
	ret = devm_regulator_bulk_get(dev, 3, w->rails);
	if (ret)
		return dev_err_probe(dev, ret, "WCN supplies\n");
	w->clocks[0].id = "clk_32k";
	w->clocks[1].id = "enable";
	ret = devm_clk_bulk_get(dev, 2, w->clocks);
	if (ret)
		return dev_err_probe(dev, ret, "WCN clocks\n");
	w->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(w->reset))
		return dev_err_probe(dev, PTR_ERR(w->reset), "WCN reset\n");
	w->enable = devm_gpiod_get(dev, "enable", GPIOD_OUT_LOW);
	if (IS_ERR(w->enable))
		return dev_err_probe(dev, PTR_ERR(w->enable), "WCN enable\n");
	for (i = 0; i < ARRAY_SIZE(uv); i++) {
		ret = regulator_set_voltage(w->rails[i].consumer, uv[i], uv[i]);
		if (ret)
			return dev_err_probe(dev, ret, "WCN rail %d\n", i);
	}
	w->seq.dev = dev;
	w->seq.ops = &wcn_ops;
	w->seq.owner = THIS_MODULE;
	platform_set_drvdata(pdev, w);
	return mmc_pwrseq_register(&w->seq);
}

static void wcn_remove(struct platform_device *pdev)
{
	struct wcn_seq *w = platform_get_drvdata(pdev);

	mmc_pwrseq_unregister(&w->seq);
	wcn_off(w);
}

static const struct of_device_id wcn_match[] = {
	{ .compatible = "sprd,uws6152-wcn-pwrseq" }, {}
};
MODULE_DEVICE_TABLE(of, wcn_match);
static struct platform_driver wcn_driver = {
	.probe = wcn_probe,
	.remove = wcn_remove,
	.driver = { .name = "uws6152-wcn", .of_match_table = wcn_match },
};
module_platform_driver(wcn_driver);
MODULE_LICENSE("GPL");
