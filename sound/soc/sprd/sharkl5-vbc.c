// SPDX-License-Identifier: GPL-2.0-only
/* SharkL5 AP01 PCM and SC2730 digital audio, based on UNISOC VBC v4. */
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/spi/spi.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <sound/soc.h>
#include <sound/pcm_params.h>
#include "sprd-pcm-dma.h"
#include "sharkl5-audcp.h"
#include "sharkl5-vbc-abi.h"

/* SC2730 PMIC addresses, distinct from the AUDCP digital register window.
 * Mirror the 4.14.98 AUDIF supplies and normal codec routes.
 */
struct sc2730_step {
	u16 reg, mask, clear;
	u32 delay_us, undo_us;
};

static const struct sc2730_step common_path[] = {
	{ 0x1808, BIT(4) }, /* analog register access */
	{ 0x1000, BIT(13) | BIT(9) | BIT(4) }, /* VB, BG, BIAS */
	{ 0x180c, BIT(7) | BIT(1) | BIT(0) }, /* SCLK, AUDIF */
	{ 0x1b94, BIT(1) }, /* 6.5 MHz TX inversion */
	{ 0x1b78, BIT(8) }, /* crystal */
	{ 0x0100, BIT(1) }, /* TOPA clock */
	{ 0x0140, BIT(4), BIT(4) }, /* clear 5P mode */
	{ 0x0110, BIT(8) }, /* AUDIF ET */
	{ 0x1068, BIT(15) | BIT(13) | BIT(12) | BIT(11) },
	{ 0x1100, BIT(9) | BIT(1) }, /* DCL and soft driver clock */
	{ 0x10fc, BIT(15) | BIT(10) | BIT(0) }, /* DCL reset release */
};

static const struct sc2730_step capture_path[] = {
	{ 0x1074, BIT(11) | BIT(10) }, /* ADC bias and reference */
	{ 0x1068, BIT(9) },
	{ 0x1004, BIT(0) }, /* MIC1 bias */
	{ 0x1078, BIT(1) }, /* MIC1 -> left PGA */
	{ 0x1074, BIT(9) | BIT(5) },
	{ 0x1074, BIT(1) | BIT(3), BIT(1) | BIT(3) },
	{ 0x1074, BIT(7), 0, 60000 },
	{ 0x0108, BIT(3) },
};

static const struct sc2730_step playback_path[] = {
	{ 0x1068, BIT(8) | BIT(2) },
	{ 0x1100, BIT(0) | BIT(2) },
	{ 0x0108, BIT(2) | BIT(4) },
	{ 0x108c, 7, BIT(1) }, /* DAS DC offset 1 */
	{ 0x010c, 0x3fff, 0x3fff ^ ((6 << 7) | 6) },
	{ 0x10b8, 0xf800, 0xf800, 100 },
	{ 0x108c, BIT(3), 0, 100, 100 },
	{ 0x10c0, 0xc0, 0, 10, 100 },
	{ 0x10b8, 0xf800, 0xb800, 20000, 10 },
	{ 0x10c0, 0xc0, 0xc0, 100, 20000 },
	{ 0x1098, BIT(4), 0, 100, 10 }, /* SDAPA */
};

static const struct sc2730_step speaker_pa[] = {
	{ 0x1094, 0xf, 0xc }, /* Music/Handsfree SPKL gain 3 */
	{ 0x10ac, BIT(5) | BIT(0), BIT(5) | BIT(0) }, /* class AB, de-pop */
	{ 0x10b4, 7 << 9, 5 << 9, 1000 },
	{ 0x10ac, BIT(6), 0, 60000, 2000 },
};

struct sc2730_path {
	unsigned int saved[16];
	const struct sc2730_step *steps;
	unsigned int count;
};

struct shark_audio {
	struct regmap *pmic;
	struct sc2730_path shared, path[2], pa;
	unsigned int users;
	u32 lrclk[2];
	void __iomem *base;
	struct regmap *ahb;
	struct clk_bulk_data *clks;
	int nclks;
	struct sprd_pcm_dma_params dma[2];
};

static void sc2730_restore(struct shark_audio *a, struct sc2730_path *path)
{
	while (path->count) {
		unsigned int i = --path->count;
		const struct sc2730_step *s = &path->steps[i];

		regmap_update_bits(a->pmic, s->reg, s->mask, path->saved[i]);
		if (s->undo_us)
			fsleep(s->undo_us);
	}
}

static int sc2730_enable(struct shark_audio *a, struct sc2730_path *path,
			 const struct sc2730_step *steps, unsigned int n)
{
	int ret;

	if (n > ARRAY_SIZE(path->saved))
		return -EOVERFLOW;
	path->steps = steps;
	while (path->count < n) {
		unsigned int i = path->count;
		const struct sc2730_step *s = &steps[i];

		ret = regmap_read(a->pmic, s->reg, &path->saved[i]);
		if (ret)
			goto undo;
		path->count++;
		ret = regmap_update_bits(a->pmic, s->reg, s->mask, s->mask & ~s->clear);
		if (ret)
			goto undo;
		if (s->reg == 0x1074 && s->mask == (BIT(1) | BIT(3))) {
			/* ADL clock reset, then ADL reset 0 -> 1 -> 0 across power-up. */
			ret = regmap_set_bits(a->pmic, 0x1074, BIT(1));
			if (!ret)
				ret = regmap_clear_bits(a->pmic, 0x1074, BIT(1));
			udelay(4);
			if (!ret)
				ret = regmap_set_bits(a->pmic, 0x1074, BIT(3));
			udelay(4);
			if (ret)
				goto undo;
		}
		if (s->reg == 0x1074 && s->mask == BIT(7)) {
			ret = regmap_clear_bits(a->pmic, 0x1074, BIT(3));
			if (ret)
				goto undo;
		}
		if (s->delay_us)
			fsleep(s->delay_us);
		if (s->reg == 0x0100) {
			ret = regmap_set_bits(a->pmic, 0x0104, BIT(2) | BIT(1));
			if (ret)
				goto undo;
			udelay(10);
			ret = regmap_clear_bits(a->pmic, 0x0104, BIT(2) | BIT(1));
			if (ret)
				goto undo;
		}
		if (s->reg == 0x10fc)
			usleep_range(200, 300);
	}
	return 0;
undo:
	sc2730_restore(a, path);
	return ret;
}

/* ASoC serializes startup/shutdown on this single PCM link. */
static int sc2730_start(struct shark_audio *a, int stream)
{
	int ret;

	if (!a->users) {
		ret = sc2730_enable(a, &a->shared, common_path, ARRAY_SIZE(common_path));
		if (ret)
			return ret;
	}
	if (stream)
		ret = sc2730_enable(a, &a->path[stream], capture_path, ARRAY_SIZE(capture_path));
	else
		ret = sc2730_enable(a, &a->path[stream], playback_path, ARRAY_SIZE(playback_path));
	if (!ret)
		a->users++;
	else if (!a->users)
		sc2730_restore(a, &a->shared);
	return ret;
}

static void audio_update(struct shark_audio *a, u32 reg, u32 mask, u32 val)
{
	writel((readl(a->base + reg) & ~mask) | (val & mask), a->base + reg);
}

/* VBC v4 controls use the control type in parameter 0 and stream -1.
 * Startup reload is disabled for these controls on the shipping DSP.
 */
static int ap01_playback_controls(struct device *dev)
{
	struct vbc_dg_para gain = {
		.dg_id = VBC_DG_DAC0, .dg_left = 0x18, .dg_right = 0x18,
	};
	struct vbc_mute_dg_para unmute = { .mdg_id = VBC_MDG_DAC0_DSP };
	int ret;

	ret = sharkl5_vbc_command(dev, 9, 3, U32_MAX, &gain, sizeof(gain));
	if (!ret)
		ret = sharkl5_vbc_command(dev, 9, 1, U32_MAX, &unmute, sizeof(unmute));
	if (ret)
		return ret;
	unmute.mdg_id = VBC_MDG_AP01;
	return sharkl5_vbc_command(dev, 9, 1, U32_MAX, &unmute, sizeof(unmute));
}

static int ap01_command(struct device *dev, int stream, bool start)
{
	struct sprd_vbc_stream_startup_shutdown args = {};
	struct snd_pcm_startup_paras *p = &args.startup_para;
	int i;

	args.stream_info.stream = stream;
	if (!start)
		return sharkl5_vbc_command(dev, 5, 0, stream, &args, sizeof(args));
	for (i = 0; i < ARRAY_SIZE(p->mux_tx); i++) {
		p->mux_tx[i].id = i;
		p->mux_tx[i].val = i < 2 ? VBC_IIS_PORT_IIS0 : VBC_IIS_PORT_IIS2;
		p->tx_wd[i].id = i;
		p->tx_wd[i].value = i < 2 ? WD_24BIT : WD_16BIT;
		p->tx_lr_mod[i].id = i;
	}
	for (i = 0; i < ARRAY_SIZE(p->mux_rx); i++) {
		p->mux_rx[i].id = i;
		p->mux_rx[i].val = i == 3 ? 3 : 1;
		p->rx_wd[i].id = i;
		p->rx_wd[i].value = i < 3 ? WD_24BIT : WD_16BIT;
		p->rx_lr_mod[i].id = i;
	}
	for (i = 0; i < ARRAY_SIZE(p->iis_do); i++) {
		p->iis_do[i].id = i;
		p->iis_do[i].val = i == 3 ? IIS_DO_VAL_DAC2 : (i < 3 ? i : 0);
	}
	for (i = 0; i < ARRAY_SIZE(p->mst_sel_para); i++)
		p->mst_sel_para[i].id = i;
	p->iis_master_para.vbc_startup_reload = 1;
	p->ivs_smtpa.iv_adc_id = 1;
	p->voice_record_type = 1;
	return sharkl5_vbc_command(dev, 4, 0, stream, &args, sizeof(args));
}

static int shark_startup(struct snd_pcm_substream *s, struct snd_soc_dai *dai)
{
	struct shark_audio *a = dev_get_drvdata(dai->dev);
	int ret;

	if (!a->ahb) {
		struct snd_soc_pcm_runtime *rtd = snd_soc_substream_to_rtd(s);
		struct shark_audio *codec = dev_get_drvdata(snd_soc_rtd_to_codec(rtd, 0)->dev);

		/* Vendor be_switch: IIS0 playback, IIS1 capture to audio top. */
		ret = regmap_set_bits(codec->ahb, 0x3c, BIT(s->stream));
		if (ret)
			return ret;
		ret = ap01_command(dai->dev->parent, s->stream, true);
		if (ret)
			return ret;
		if (!s->stream) {
			ret = ap01_playback_controls(dai->dev->parent);
			if (ret) {
				ap01_command(dai->dev->parent, s->stream, false);
				return ret;
			}
		}
		snd_soc_dai_set_dma_data(dai, s, &a->dma[s->stream]);
	}
	ret = clk_bulk_prepare_enable(a->nclks, a->clks);
	if (ret) {
		if (!a->ahb)
			ap01_command(dai->dev->parent, s->stream, false);
		return ret;
	}
	if (a->ahb) {
		ret = regmap_set_bits(a->ahb, 0, BIT(20));
		if (!ret)
			ret = sc2730_start(a, s->stream);
		if (!ret && s->stream) {
			a->lrclk[0] = readl(a->base + 8);
			a->lrclk[1] = readl(a->base + 0x34);
			audio_update(a, 8, BIT(2), BIT(2));
			audio_update(a, 0x34, BIT(0), BIT(0));
		}
		if (ret)
			clk_bulk_disable_unprepare(a->nclks, a->clks);
	}
	return ret;
}

static int shark_prepare(struct snd_pcm_substream *s, struct snd_soc_dai *dai)
{
	struct shark_audio *a = dev_get_drvdata(dai->dev);
	unsigned int status;
	int ret;

	if (!a->ahb || s->stream || a->pa.count)
		return 0;
	ret = regmap_read(a->pmic, 0x1184, &status);
	if (ret)
		return ret;
	if (status & GENMASK(9, 8)) {
		dev_err(dai->dev, "SC2730 PA short status %#x\n", status);
		return 0; /* keep PA off without blocking the digital PCM */
	}
	ret = sc2730_enable(a, &a->pa, speaker_pa, ARRAY_SIZE(speaker_pa));
	if (ret)
		return ret;
	ret = regmap_read_poll_timeout(a->pmic, 0x11b0, status, status & BIT(8),
				       1000, 135000);
	if (ret) {
		sc2730_restore(a, &a->pa);
		dev_err_ratelimited(dai->dev, "SC2730 PA de-pop failed: %d\n", ret);
		if (ret == -ETIMEDOUT)
			return 0;
	}
	return ret;
}

static void shark_shutdown(struct snd_pcm_substream *s, struct snd_soc_dai *dai)
{
	struct shark_audio *a = dev_get_drvdata(dai->dev);

	if (!a->ahb)
		ap01_command(dai->dev->parent, s->stream, false);
	else {
		if (!s->stream)
			sc2730_restore(a, &a->pa);
		audio_update(a, 0, s->stream ? 0xa : 5, 0);
		if (s->stream) {
			audio_update(a, 8, BIT(2), a->lrclk[0]);
			audio_update(a, 0x34, BIT(0), a->lrclk[1]);
		}
		sc2730_restore(a, &a->path[s->stream]);
		if (!--a->users)
			sc2730_restore(a, &a->shared);
	}
	clk_bulk_disable_unprepare(a->nclks, a->clks);
}

static int shark_params(struct snd_pcm_substream *s, struct snd_pcm_hw_params *params,
			struct snd_soc_dai *dai)
{
	struct shark_audio *a = dev_get_drvdata(dai->dev);

	if (a->ahb) {
		/* SC2730 digital path, fixed 48 kHz on both converters. */
		if (s->stream) {
			audio_update(a, 0x18, 0xf, 12);
			audio_update(a, 0, 0xa, params_channels(params) == 2 ? 0xa : 2);
		} else {
			audio_update(a, 0xc, BIT(15) | 0xf, 1);
			audio_update(a, 0x38, 0xffff, 0x9999);
			audio_update(a, 0x3c, 0xff, 1);
			audio_update(a, 0x10, 0xffff, 0);
			audio_update(a, 0x84, 0xffff, 0x3303);
			audio_update(a, 0x88, 1, 0);
			audio_update(a, 0, 5, params_channels(params) == 2 ? 5 : 1);
		}
	} else if (s->stream) {
		audio_update(a, 0x24, GENMASK(24, 16) | (3 << 9), (160 << 16) | (3 << 9));
		audio_update(a, 0x28, 0xf0, 0);
		audio_update(a, 0x2c, 0xc, 0xc);
	} else {
		audio_update(a, 0x20, GENMASK(10, 0), 160 | (3 << 9));
	}
	return 0;
}

static int shark_trigger(struct snd_pcm_substream *s, int cmd, struct snd_soc_dai *dai)
{
	struct shark_audio *a = dev_get_drvdata(dai->dev);
	u32 lanes = s->runtime->channels == 2 ? 3 : 1;
	u32 fifo = lanes << (s->stream ? 12 : 8);
	u32 dma = lanes << (s->stream ? 2 : 0);
	int ret = 0;

	if (a->ahb)
		return 0;
	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
	case SNDRV_PCM_TRIGGER_PAUSE_RELEASE:
		writel(BIT(2 + s->stream), a->base + 0x30);
		if (!s->stream) {
			writel(0, a->base);
			if (lanes == 3)
				writel(0, a->base + 4);
		}
		audio_update(a, 0x2c, fifo, fifo);
		audio_update(a, 0x50, dma, dma);
		ret = sharkl5_vbc_command(dai->dev->parent, 7, 0, s->stream, NULL, 0);
		if (!ret)
			return 0;
		fallthrough;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
	case SNDRV_PCM_TRIGGER_PAUSE_PUSH:
		audio_update(a, 0x50, dma, 0);
		audio_update(a, 0x2c, fifo, 0);
		return ret;
	default:
		return -EINVAL;
	}
}

static const struct snd_soc_dai_ops shark_ops = {
	.startup = shark_startup, .shutdown = shark_shutdown,
	.hw_params = shark_params, .prepare = shark_prepare, .trigger = shark_trigger,
};

static const struct snd_soc_component_driver shark_component = {
	.name = "sharkl5-audio",
};

struct shark_card {
	struct snd_soc_card card;
	struct snd_soc_dai_link link;
	struct snd_soc_dai_link_component parts[3];
};

static void shark_put_node(void *data)
{
	of_node_put(data);
}

static int shark_card_probe(struct device *dev)
{
	static const char * const props[] = { "sprd,cpu", "sprd,codec", "sprd,platform" };
	struct shark_card *c;
	int i, ret;

	c = devm_kzalloc(dev, sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	for (i = 0; i < ARRAY_SIZE(props); i++) {
		struct device_node *node = of_parse_phandle(dev->of_node, props[i], 0);

		if (!node)
			return -EINVAL;
		ret = devm_add_action_or_reset(dev, shark_put_node, node);
		if (ret)
			return ret;
		c->parts[i].of_node = node;
	}
	c->parts[0].dai_name = "sharkl5-ap01";
	c->parts[1].dai_name = "sc2730-digital";
	c->link.cpus = &c->parts[0];
	c->link.codecs = &c->parts[1];
	c->link.platforms = &c->parts[2];
	c->link.num_cpus = c->link.num_codecs = c->link.num_platforms = 1;
	c->link.name = c->link.stream_name = "AP01";
	c->link.nonatomic = 1;
	c->card.name = "UWS6152";
	c->card.owner = THIS_MODULE;
	c->card.dev = dev;
	c->card.dai_link = &c->link;
	c->card.num_links = 1;
	ret = devm_snd_soc_register_card(dev, &c->card);
	if (ret)
		return dev_err_probe(dev, ret, "AP01 card registration\n");
	return 0;
}

static int shark_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct snd_soc_dai_driver *dai;
	struct shark_audio *a;
	struct resource *res;
	u32 offset;
	int i, j;

	if (of_device_is_compatible(np, "sprd,uws6152-audio"))
		return shark_card_probe(dev);
	a = devm_kzalloc(dev, sizeof(*a), GFP_KERNEL);
	dai = devm_kzalloc(dev, sizeof(*dai), GFP_KERNEL);
	if (!a || !dai)
		return -ENOMEM;
	a->base = devm_platform_get_and_ioremap_resource(pdev, 0, &res);
	if (IS_ERR(a->base))
		return PTR_ERR(a->base);
	a->nclks = devm_clk_bulk_get_all(dev, &a->clks);
	if (a->nclks < 0)
		return dev_err_probe(dev, a->nclks, "audio clocks\n");
	if (of_device_is_compatible(np, "sprd,sharkl5-vbc")) {
		dai->name = "sharkl5-ap01";
		if (of_property_read_u32(np, "sprd,vbc-phy-offset", &offset))
			return -EINVAL;
		for (i = 0; i < 2; i++) {
			struct sprd_pcm_dma_params *dma = &a->dma[i];

			dma->interleaved = true;
			dma->chan_name[0] = i ? "normal_c_l" : "normal_p_l";
			dma->chan_name[1] = i ? "normal_c_r" : "normal_p_r";
			for (j = 0; j < 2; j++) {
				dma->dev_phys[j] = res->start - offset + i * 8 + j * 4;
				dma->datawidth[j] = 2;
				dma->fragment_len[j] = 80 * 2;
			}
		}
	} else {
		struct device_node *node = of_parse_phandle(np, "sprd,audio-pmic", 0);
		struct device *pmic;

		if (!node)
			return -EINVAL;
		pmic = bus_find_device_by_of_node(&spi_bus_type, node);
		of_node_put(node);
		if (!pmic)
			return -EPROBE_DEFER;
		a->pmic = dev_get_regmap(pmic, NULL);
		put_device(pmic);
		if (!a->pmic)
			return -EPROBE_DEFER;
		dai->name = "sc2730-digital";
		a->ahb = syscon_regmap_lookup_by_phandle(np, "sprd,syscon-agcp-ahb");
		if (IS_ERR(a->ahb))
			return PTR_ERR(a->ahb);
	}
	dai->ops = &shark_ops;
	dai->playback = (struct snd_soc_pcm_stream) {
		.stream_name = "Playback", .channels_min = 1, .channels_max = 2,
		.rates = SNDRV_PCM_RATE_48000, .formats = SNDRV_PCM_FMTBIT_S16_LE,
	};
	dai->capture = dai->playback;
	dai->capture.stream_name = "Capture";
	platform_set_drvdata(pdev, a);
	return devm_snd_soc_register_component(dev, &shark_component, dai, 1);
}

static const struct of_device_id shark_match[] = {
	{ .compatible = "sprd,sharkl5-vbc" },
	{ .compatible = "sprd,sharkl5-sc2730-digital" },
	{ .compatible = "sprd,uws6152-audio" },
	{}
};
MODULE_DEVICE_TABLE(of, shark_match);
static struct platform_driver shark_driver = {
	.probe = shark_probe,
	.driver = { .name = "sharkl5-vbc", .of_match_table = shark_match },
};
module_platform_driver(shark_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("SharkL5 AP01 and SC2730 digital audio");
