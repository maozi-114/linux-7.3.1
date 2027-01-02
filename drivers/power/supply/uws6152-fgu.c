// SPDX-License-Identifier: GPL-2.0-only
/* SC2730 telemetry. Leave the charger, saved SOC and coulomb counter alone. */
#include <linux/delay.h>
#include <linux/devm-helpers.h>
#include <linux/extcon.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/nvmem-consumer.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>

struct watch_fgu {
	struct regmap *map;
	struct power_supply *psy;
	struct power_supply *usb;
	struct extcon_dev *extcon;
	struct notifier_block vbus_nb;
	struct delayed_work refresh;
	u32 base;
	int adc_per_v;
};

/* VBUS and net battery current are independent under load. */
static enum power_supply_property usb_props[] = { POWER_SUPPLY_PROP_ONLINE };

static int watch_usb_get(struct power_supply *psy, enum power_supply_property prop,
			 union power_supply_propval *val)
{
	struct watch_fgu *f = power_supply_get_drvdata(psy);
	int online = extcon_get_state(f->extcon, EXTCON_USB);

	if (online < 0)
		return online;
	val->intval = online;
	return 0;
}

static const struct power_supply_desc watch_usb_desc = {
	.name = "usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.properties = usb_props,
	.num_properties = ARRAY_SIZE(usb_props),
	.get_property = watch_usb_get,
};

static int watch_vbus(struct notifier_block *nb, unsigned long event, void *data)
{
	struct watch_fgu *f = container_of(nb, struct watch_fgu, vbus_nb);

	power_supply_changed(f->usb);
	power_supply_changed(f->psy);
	return NOTIFY_OK;
}

static enum power_supply_property watch_props[] = {
	POWER_SUPPLY_PROP_PRESENT, POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_VOLTAGE_NOW, POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CAPACITY,
};

static int watch_get(struct power_supply *psy, enum power_supply_property prop,
		     union power_supply_propval *val)
{
	struct watch_fgu *f = power_supply_get_drvdata(psy);
	struct power_supply_battery_info *info = psy->battery_info;
	unsigned int raw;
	int ret, mv, ma, ocv;

	if (prop == POWER_SUPPLY_PROP_PRESENT) {
		/* UWS6152 watch has a permanently installed pack. */
		val->intval = 1;
		return 0;
	}
	ret = regmap_read(f->map, f->base + 0x2c, &raw);
	if (ret)
		return ret;
	/* The board uses the reference 20 milliohm shunt. */
	ma = DIV_ROUND_CLOSEST(((int)raw - 8192) * 1000, 4 * f->adc_per_v);
	if (prop == POWER_SUPPLY_PROP_CURRENT_NOW) {
		val->intval = ma * 1000;
		return 0;
	}
	if (prop == POWER_SUPPLY_PROP_STATUS) {
		val->intval = ma > 0 ? POWER_SUPPLY_STATUS_CHARGING :
			ma < 0 ? POWER_SUPPLY_STATUS_DISCHARGING : POWER_SUPPLY_STATUS_UNKNOWN;
		return 0;
	}
	ret = regmap_read(f->map, f->base + 0x20, &raw);
	if (ret)
		return ret;
	mv = DIV_ROUND_CLOSEST((int)raw * 1000, f->adc_per_v);
	if (prop == POWER_SUPPLY_PROP_VOLTAGE_NOW) {
		val->intval = mv * 1000;
		return 0;
	}
	if (prop != POWER_SUPPLY_PROP_CAPACITY || !info)
		return -ENODATA;
	/* The stock pack has a single 20 degree OCV curve. */
	ocv = mv * 1000 - div_s64((s64)ma * info->factory_internal_resistance_uohm, 1000);
	ret = power_supply_batinfo_ocv2cap(info, ocv, 20);
	if (ret < 0)
		return ret;
	val->intval = ret;
	return 0;
}

static const struct power_supply_desc watch_desc = {
	.name = "sc27xx-fgu",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = watch_props,
	.num_properties = ARRAY_SIZE(watch_props),
	.get_property = watch_get,
};

static void watch_refresh(struct work_struct *work)
{
	struct watch_fgu *f = container_of(to_delayed_work(work), struct watch_fgu, refresh);

	power_supply_changed(f->psy);
	schedule_delayed_work(&f->refresh, 15 * HZ);
}

static int watch_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct power_supply_config cfg = { .fwnode = dev_fwnode(dev) };
	struct watch_fgu *f;
	u16 cal;
	int ret;

	f = devm_kzalloc(dev, sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	f->extcon = extcon_get_edev_by_phandle(dev, 0);
	if (IS_ERR(f->extcon))
		return dev_err_probe(dev, PTR_ERR(f->extcon), "VBUS extcon\n");
	f->map = dev_get_regmap(dev->parent, NULL);
	if (!f->map)
		return -ENODEV;
	ret = of_property_read_u32(dev->of_node, "reg", &f->base);
	if (ret)
		return ret;
	ret = nvmem_cell_read_u16(dev, "fgu_calib", &cal);
	if (ret)
		return dev_err_probe(dev, ret, "FGU calibration\n");
	f->adc_per_v = DIV_ROUND_CLOSEST(((cal & 0x1ff) + 6963 - 4096 - 256) * 10, 42);
	ret = regmap_set_bits(f->map, 0x1808, BIT(7));
	if (ret)
		return ret;
	ret = regmap_set_bits(f->map, 0x1810, BIT(6));
	if (ret)
		return ret;
	/* Allow one full 2 Hz sample before publishing the battery. */
	msleep(550);
	cfg.drv_data = f;
	f->psy = devm_power_supply_register(dev, &watch_desc, &cfg);
	if (IS_ERR(f->psy))
		return dev_err_probe(dev, PTR_ERR(f->psy), "battery registration\n");
	cfg.fwnode = NULL;
	f->usb = devm_power_supply_register(dev, &watch_usb_desc, &cfg);
	if (IS_ERR(f->usb))
		return dev_err_probe(dev, PTR_ERR(f->usb), "USB supply\n");
	f->vbus_nb.notifier_call = watch_vbus;
	ret = devm_extcon_register_notifier(dev, f->extcon, EXTCON_USB, &f->vbus_nb);
	if (ret)
		return ret;
	ret = devm_delayed_work_autocancel(dev, &f->refresh, watch_refresh);
	if (ret)
		return ret;
	schedule_delayed_work(&f->refresh, 15 * HZ);
	return 0;
}

static const struct of_device_id watch_match[] = {
	{ .compatible = "sprd,uws6152-fgu" }, {}
};
static struct platform_driver watch_driver = {
	.probe = watch_probe,
	.driver = { .name = "uws6152-fgu", .of_match_table = watch_match },
};
module_platform_driver(watch_driver);
MODULE_LICENSE("GPL");
