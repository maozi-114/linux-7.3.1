// SPDX-License-Identifier: GPL-2.0-only
/* CO5300 command-mode AMOLED, UWS6152 QC HD panel.
 * Commands and timings transcribed from board/running-fdt.dts.
 */
#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_modes.h>
#include <drm/drm_panel.h>

struct co5300 {
	struct drm_panel panel;
	struct mipi_dsi_device *dsi;
	struct gpio_desc *reset;
	struct backlight_device *backlight;
	bool prepared;
};

static struct co5300 *to_co5300(struct drm_panel *panel)
{
	return container_of(panel, struct co5300, panel);
}

static int co5300_brightness(struct backlight_device *bl)
{
	struct co5300 *ctx = bl_get_data(bl);
	u8 command[] = { 0x51, backlight_get_brightness(bl) };
	ssize_t ret;

	if (!ctx->prepared)
		return 0;
	/* The panel's vendor table uses an 8-bit 0x51 payload, not 16-bit. */
	ret = mipi_dsi_dcs_write_buffer(ctx->dsi, command, sizeof(command));
	return ret < 0 ? ret : 0;
}

static const struct backlight_ops co5300_backlight_ops = {
	.update_status = co5300_brightness,
	.options = BL_CORE_SUSPENDRESUME,
};

static int co5300_prepare(struct drm_panel *panel)
{
	struct co5300 *ctx = to_co5300(panel);
	struct mipi_dsi_multi_context dsi_ctx = { .dsi = ctx->dsi };

	/* reset-gpios is ACTIVE_LOW; vendor sequence is physical 1,0,1. */
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(5);
	gpiod_set_value_cansleep(ctx->reset, 1);
	msleep(5);
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0xfe, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x36, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x3a, 0x77);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x35, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x53, 0x20);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x51, 0x00);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x63, 0xff);
	/* Inclusive panel RAM window [22,433] is 412 pixels wide. */
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x2a, 0x00, 0x16, 0x01, 0xb1);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x2b, 0x00, 0x00, 0x01, 0xf5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x31, 0x00, 0x16, 0x01, 0xb1);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x30, 0x00, 0x00, 0x01, 0xf5);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x12);
	mipi_dsi_dcs_write_seq_multi(&dsi_ctx, 0x11);
	mipi_dsi_msleep(&dsi_ctx, 120);
	if (dsi_ctx.accum_err) {
		gpiod_set_value_cansleep(ctx->reset, 1);
		return dsi_ctx.accum_err;
	}
	ctx->prepared = true;
	return 0;
}

static int co5300_enable(struct drm_panel *panel)
{
	struct co5300 *ctx = to_co5300(panel);
	int ret = mipi_dsi_dcs_set_display_on(ctx->dsi);

	if (ret < 0)
		return ret;
	msleep(50);
	return 0;
}

static int co5300_disable(struct drm_panel *panel)
{
	int ret = mipi_dsi_dcs_set_display_off(to_co5300(panel)->dsi);

	msleep(50);
	return ret;
}

static int co5300_unprepare(struct drm_panel *panel)
{
	struct co5300 *ctx = to_co5300(panel);
	int ret = mipi_dsi_dcs_enter_sleep_mode(ctx->dsi);

	msleep(120);
	ctx->prepared = false;
	/* Vendor reset-off sequence holds physical high for 5 ms. */
	gpiod_set_value_cansleep(ctx->reset, 0);
	msleep(5);
	return ret;
}

static int co5300_get_modes(struct drm_panel *panel,
			   struct drm_connector *connector)
{
	static const struct drm_display_mode mode = {
		/* Command-mode refresh follows the panel's external TE, not
		 * the DSI byte clock. Measured period is about 16.715 ms.
		 */
		.clock = 12374,
		.hdisplay = 412, .hsync_start = 412,
		.hsync_end = 412, .htotal = 412,
		.vdisplay = 502, .vsync_start = 502,
		.vsync_end = 502, .vtotal = 502,
		.type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
	};
	struct drm_display_mode *m = drm_mode_duplicate(connector->dev, &mode);

	if (!m)
		return -ENOMEM;
	drm_mode_set_name(m);
	drm_mode_probed_add(connector, m);
	connector->display_info.width_mm = 42;
	connector->display_info.height_mm = 43;
	return 1;
}

static const struct drm_panel_funcs co5300_funcs = {
	.prepare = co5300_prepare,
	.enable = co5300_enable,
	.disable = co5300_disable,
	.unprepare = co5300_unprepare,
	.get_modes = co5300_get_modes,
};

static int co5300_probe(struct mipi_dsi_device *dsi)
{
	struct backlight_properties props = { .type = BACKLIGHT_RAW,
		.max_brightness = 255, .brightness = 25 };
	struct co5300 *ctx;
	int ret;

	ctx = devm_drm_panel_alloc(&dsi->dev, struct co5300, panel,
				   &co5300_funcs, DRM_MODE_CONNECTOR_DSI);
	if (IS_ERR(ctx))
		return PTR_ERR(ctx);
	ctx->dsi = dsi;
	mipi_dsi_set_drvdata(dsi, ctx);
	ctx->reset = devm_gpiod_get(&dsi->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset))
		return dev_err_probe(&dsi->dev, PTR_ERR(ctx->reset), "reset GPIO\n");
	dsi->lanes = 1;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_LPM;
	/* Linux DSI rate fields are Hz; vendor DT rates are kHz. */
	dsi->hs_rate = 368000000;
	dsi->lp_rate = 20000000;
	ctx->panel.prepare_prev_first = true;
	ctx->backlight = devm_backlight_device_register(&dsi->dev,
		"sprd_backlight", &dsi->dev, ctx, &co5300_backlight_ops, &props);
	if (IS_ERR(ctx->backlight))
		return PTR_ERR(ctx->backlight);
	ctx->panel.backlight = ctx->backlight;
	drm_panel_add(&ctx->panel);
	ret = mipi_dsi_attach(dsi);
	if (ret)
		drm_panel_remove(&ctx->panel);
	return ret;
}

static void co5300_remove(struct mipi_dsi_device *dsi)
{
	struct co5300 *ctx = mipi_dsi_get_drvdata(dsi);

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
}

static const struct of_device_id co5300_of_match[] = {
	{ .compatible = "chipone,co5300-uws6152" },
	{ }
};
MODULE_DEVICE_TABLE(of, co5300_of_match);
static struct mipi_dsi_driver co5300_driver = {
	.probe = co5300_probe,
	.remove = co5300_remove,
	.driver = { .name = "panel-chipone-co5300",
		.of_match_table = co5300_of_match },
};
module_mipi_dsi_driver(co5300_driver);
MODULE_DESCRIPTION("UWS6152 CO5300 412x502 command-mode AMOLED");
MODULE_LICENSE("GPL");
