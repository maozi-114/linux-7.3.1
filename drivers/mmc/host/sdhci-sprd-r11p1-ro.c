// SPDX-License-Identifier: GPL-2.0
/* R11P1 first enumeration diagnostic. Derived from sdhci-sprd.c
 * Copyright (C) 2018 Spreadtrum, Inc.
 * Original author: Chunyan Zhang <chunyan.zhang@unisoc.com>
 * ADMA32 transfer; DT selects diagnostic RO or normal MMC RW.
 * Software CMD21 tuning; preserve shipping supply and pin settings.
 */
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/highmem.h>
#include <linux/iopoll.h>
#include <linux/mmc/host.h>
#include <linux/mmc/mmc.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>

#include "sdhci-pltfm.h"

#define SDHCI_SPRD_MAX_CUR 0xFFFFFF
#define SDHCI_HW_RESET_CARD BIT(3)
/* Shipping R11P1 DMA interrupt mask; no unvalidated PIO ready IRQs. */
#define SDHCI_SPRD_INT_SIGNAL_MASK 0x1B7F410B
#define SDHCI_SPRD_REG_32_BUSY_POSI 0x250
#define SDHCI_SPRD_BIT_OUTR_CLK_AUTO_EN BIT(25)
#define SDHCI_SPRD_BIT_INNR_CLK_AUTO_EN BIT(24)
#define SDHCI_SPRD_CLK_MAX_DIV 1023
struct r11p1_host {
	struct clk *mux, *source, *enable;
	unsigned long base_rate;
	u32 hs_delay, ddr_delay, hs200_delay, hs400_delay;
	/* Metadata only: never log FIFO words or user block contents. */
	u32 ext_csd_words, ext_csd_irqs, ext_csd_ready;
	unsigned int ext_csd_logs;
	bool trace_ext_csd, ext_csd_dma;
	bool normal_rw;
};
#define TO_SPRD_HOST(host) ((struct r11p1_host *)sdhci_pltfm_priv(sdhci_priv(host)))
static inline u32 sdhci_sprd_readl(struct sdhci_host *host, int reg)
{
	if (unlikely(reg == SDHCI_MAX_CURRENT))
		return SDHCI_SPRD_MAX_CUR;

	if (reg == SDHCI_BUFFER && TO_SPRD_HOST(host)->trace_ext_csd)
		TO_SPRD_HOST(host)->ext_csd_words++;
	return readl_relaxed(host->ioaddr + reg);
}

static inline void sdhci_sprd_writel(struct sdhci_host *host, u32 val, int reg)
{
	/* SDHCI_MAX_CURRENT is reserved on Spreadtrum's platform */
	if (unlikely(reg == SDHCI_MAX_CURRENT))
		return;

	if (unlikely(reg == SDHCI_SIGNAL_ENABLE || reg == SDHCI_INT_ENABLE))
		val = val & SDHCI_SPRD_INT_SIGNAL_MASK;

	writel_relaxed(val, host->ioaddr + reg);
}

static inline void sdhci_sprd_writew(struct sdhci_host *host, u16 val, int reg)
{
	/* R11P1 uses the 0x00 32-bit counter starting at spec 4.00.
	 * ADMA addresses live at 0x58, never in this count register.
	 * Keep the obsolete 16-bit count zero, including the core's 4.10
	 * explicit zero write, and always use a full-width count access.
	 */
	if (reg == SDHCI_BLOCK_COUNT && host->v4_mode &&
	    host->version >= SDHCI_SPEC_400) {
		writew_relaxed(0, host->ioaddr + SDHCI_BLOCK_COUNT);
		if (host->version < SDHCI_SPEC_410)
			writel_relaxed(val, host->ioaddr + SDHCI_32BIT_BLK_CNT);
		return;
	}
	if (reg == SDHCI_32BIT_BLK_CNT && host->v4_mode &&
	    host->version >= SDHCI_SPEC_400) {
		writel_relaxed(val, host->ioaddr + reg);
		return;
	}
	/* Bootloader may leave DMA64 or extended ADMA length enabled.
	 * Our standard 8-byte ADMA32 descriptors require both disabled.
	 */
	if (reg == SDHCI_HOST_CONTROL2)
		val &= ~(SDHCI_CTRL_64BIT_ADDR | SDHCI_CTRL_ADMA2_LEN_MODE);
	/* The command starts ADMA. Publish the coherent descriptor table and
	 * order the relaxed setup writes before the controller fetches it,
	 * as in the SharkL5 4.14.98 transfer/command sequence.
	 */
	if (reg == SDHCI_COMMAND)
		wmb();
	writew_relaxed(val, host->ioaddr + reg);
}

static inline void sdhci_sprd_writeb(struct sdhci_host *host, u8 val, int reg)
{
	/*
	 * Since BIT(3) of SDHCI_SOFTWARE_RESET is reserved according to the
	 * standard specification, sdhci_reset() write this register directly
	 * without checking other reserved bits, that will clear BIT(3) which
	 * is defined as hardware reset on Spreadtrum's platform and clearing
	 * it by mistake will lead the card not work. So here we need to work
	 * around it.
	 */
	if (unlikely(reg == SDHCI_SOFTWARE_RESET)) {
		if (readb_relaxed(host->ioaddr + reg) & SDHCI_HW_RESET_CARD)
			val |= SDHCI_HW_RESET_CARD;
	}

	writeb_relaxed(val, host->ioaddr + reg);
}

static inline u32 sdhci_sprd_calc_div(u32 base_clk, u32 clk)
{
	/* R11P1: divisor zero means source/2; otherwise source/(4*div).
	 * Round up in one operation, avoiding truncated intermediate divisions.
	 */
	if (base_clk <= (u64)clk * 2)
		return 0;
	return min_t(u32, DIV_ROUND_UP_ULL(base_clk, (u64)clk * 4),
		     SDHCI_SPRD_CLK_MAX_DIV);
}

static inline void _sdhci_sprd_set_clock(struct sdhci_host *host,
					unsigned int clk)
{
	struct r11p1_host *sprd_host = TO_SPRD_HOST(host);
	u32 div, val, mask;

	sdhci_writew(host, 0, SDHCI_CLOCK_CONTROL);

	div = sdhci_sprd_calc_div(sprd_host->base_rate, clk);
	div = ((div & 0x300) >> 2) | ((div & 0xFF) << 8);
	sdhci_enable_clk(host, div);

	val = sdhci_readl(host, SDHCI_SPRD_REG_32_BUSY_POSI);
	mask = SDHCI_SPRD_BIT_OUTR_CLK_AUTO_EN | SDHCI_SPRD_BIT_INNR_CLK_AUTO_EN;
	/* Enable CLK_AUTO when the clock is greater than 400K. */
	if (clk > 400000) {
		if (mask != (val & mask)) {
			val |= mask;
			sdhci_writel(host, val, SDHCI_SPRD_REG_32_BUSY_POSI);
		}
	} else {
		if (val & mask) {
			val &= ~mask;
			sdhci_writel(host, val, SDHCI_SPRD_REG_32_BUSY_POSI);
		}
	}
}

static unsigned int r11p1_timeout(struct sdhci_host *host)
{
	return 1U << 31;
}
#define R11_DLL_CFG 0x200
#define R11_DLL_DELAY 0x204
#define R11_DLL_STS 0x210
#define R11_DLL_ENABLE BIT(21)
#define R11_DLL_LOCK BIT(18)
#define R11_DLL_CPST GENMASK(27, 24)

static void r11p1_dll(struct sdhci_host *host)
{
	u32 cfg = sdhci_readl(host, R11_DLL_CFG), status;

	/* R11P1 half-period search, matching the SharkL5 4.14 controller. */
	cfg &= ~(R11_DLL_ENABLE | R11_DLL_CPST | BIT(18) | BIT(16));
	sdhci_writel(host, cfg, R11_DLL_CFG);
	usleep_range(1000, 1250);
	cfg |= GENMASK(31, 30) | R11_DLL_CPST | BIT(18) | BIT(16) | 0xc23;
	sdhci_writel(host, cfg, R11_DLL_CFG);
	usleep_range(1000, 1250);
	sdhci_writel(host, cfg | R11_DLL_ENABLE, R11_DLL_CFG);
	usleep_range(1000, 1250);
	if (read_poll_timeout(sdhci_readl, status, status & R11_DLL_LOCK,
			      2000, USEC_PER_SEC, false, host, R11_DLL_STS)) {
		dev_err(mmc_dev(host->mmc), "R11P1 DLL lock timeout: %08x\n", status);
		sdhci_writew(host, 0, SDHCI_CLOCK_CONTROL);
		host->mmc->actual_clock = 0;
	}
}

static void r11p1_clock(struct sdhci_host *host, unsigned int clock)
{
	struct r11p1_host *p = TO_SPRD_HOST(host);
	u32 div, invert;
	if (!clock) {
		sdhci_writew(host, 0, SDHCI_CLOCK_CONTROL);
		host->mmc->actual_clock = 0;
		return;
	}
	clock = min(clock, host->mmc->f_max);
	/* Same low-speed sampling inversion used by shipping R11P1. */
	invert = sdhci_readl(host, 0x208);
	if (clock <= 400000)
		invert |= BIT(13) | BIT(21);
	else
		invert &= ~(BIT(13) | BIT(21));
	sdhci_writel(host, invert, 0x208);
	_sdhci_sprd_set_clock(host, clock);
	div = sdhci_sprd_calc_div(p->base_rate, clock);
	host->mmc->actual_clock = p->base_rate / (div ? 4 * div : 2);
	if (clock > 52000000 && clock != host->clock)
		r11p1_dll(host);
}
static unsigned int r11p1_max_clock(struct sdhci_host *host)
{
	return TO_SPRD_HOST(host)->base_rate / 2;
}
static unsigned int r11p1_min_clock(struct sdhci_host *host)
{
	return max_t(unsigned long, 100000,
		DIV_ROUND_UP(TO_SPRD_HOST(host)->base_rate, 4 * 1023));
}
static unsigned int r11p1_ro(struct sdhci_host *host)
{
	/* This board has disable-wp; no physical WP switch is wired.
	 * Normal mode removes only the diagnostic software RO policy. */
	return !TO_SPRD_HOST(host)->normal_rw;
}
static void r11p1_power(struct sdhci_host *host, unsigned char mode,
	unsigned short vdd)
{
	/* Explicit diagnostic contract: preserve SC2730 and pad voltage state.
  * No fabricated supply, no SDHCI_POWER_CONTROL write and no power cycle.
  */
}
static void r11p1_bus_width(struct sdhci_host *host, int width)
{
	u8 ctrl = sdhci_readb(host, SDHCI_HOST_CONTROL);

	/* R11P1 HOST_CONTROL matches the standard SDHCI width bits. */
	ctrl &= ~(SDHCI_CTRL_4BITBUS | SDHCI_CTRL_8BITBUS);
	if (width == MMC_BUS_WIDTH_8)
		ctrl |= SDHCI_CTRL_8BITBUS;
	else if (width == MMC_BUS_WIDTH_4)
		ctrl |= SDHCI_CTRL_4BITBUS;
	sdhci_writeb(host, ctrl, SDHCI_HOST_CONTROL);
	if (width != MMC_BUS_WIDTH_1)
		dev_info(mmc_dev(host->mmc), "R11P1 bus width=%u ctrl=%02x clock=%u\n",
			 1U << width, sdhci_readb(host, SDHCI_HOST_CONTROL),
			 host->mmc->actual_clock);
}
static void r11p1_signaling(struct sdhci_host *host, unsigned int timing)
{
	struct r11p1_host *p = TO_SPRD_HOST(host);
	u16 ctrl = sdhci_readw(host, SDHCI_HOST_CONTROL2);
	u32 delay = 0;

	ctrl &= ~SDHCI_CTRL_UHS_MASK;
	if (timing == MMC_TIMING_MMC_HS) {
		ctrl |= SDHCI_CTRL_UHS_SDR25;
		delay = p->hs_delay;
	} else if (timing == MMC_TIMING_MMC_DDR52) {
		ctrl |= SDHCI_CTRL_UHS_DDR50;
		delay = p->ddr_delay;
	} else if (timing == MMC_TIMING_MMC_HS200) {
		ctrl |= 5;
		delay = p->hs200_delay;
	} else if (timing == MMC_TIMING_MMC_HS400) {
		ctrl |= 6;
		delay = p->hs400_delay;
	}
	sdhci_writew(host, ctrl, SDHCI_HOST_CONTROL2);
	if (p->normal_rw) {
		sdhci_writel(host, delay, R11_DLL_DELAY);
		if (host->timing != timing)
			dev_info(mmc_dev(host->mmc), "R11P1 timing=%u clock=%u delay=%08x\n",
				 timing, host->mmc->actual_clock, delay);
	}
}

static int r11p1_tune(struct sdhci_host *host, u32 opcode)
{
	struct r11p1_host *p = TO_SPRD_HOST(host);
	bool hs400 = host->flags & SDHCI_HS400_TUNING;
	u32 mask = hs400 ? GENMASK(15, 8) : GENMASK(23, 8);
	u32 cfg = sdhci_readl(host, R11_DLL_CFG);
	u32 status = sdhci_readl(host, R11_DLL_STS);
	u32 base = p->hs200_delay & ~mask;
	unsigned int period = (status & 0xff) * 2;
	unsigned int i, run = 0, best = 0, end = 0, phase;
	bool pass[256];
	int ret = -EIO;

	if (!(status & R11_DLL_LOCK) || !period || period > ARRAY_SIZE(pass))
		return -EIO;
	sdhci_reset(host, SDHCI_RESET_CMD | SDHCI_RESET_DATA);
	sdhci_writel(host, cfg & ~R11_DLL_CPST, R11_DLL_CFG);
	for (i = 0; i < period; i++) {
		sdhci_writel(host, base | ((i * 0x10100) & mask), R11_DLL_DELAY);
		pass[i] = !mmc_send_tuning(host->mmc, opcode, NULL);
	}
	/* Include windows spanning the phase wrap without issuing more reads. */
	for (i = 0; i < 2 * period; i++) {
		run = pass[i % period] ? min(run + 1, period) : 0;
		if (run > best) {
			best = run;
			end = i;
		}
	}
	sdhci_writel(host, cfg, R11_DLL_CFG);
	if (best) {
		phase = ((end - best / 2) % period) * 256 / period;
		sdhci_writel(host, base | ((phase * 0x10100) & mask), R11_DLL_DELAY);
		ret = mmc_send_tuning(host->mmc, opcode, NULL);
		if (!ret) {
			p->hs200_delay = sdhci_readl(host, R11_DLL_DELAY);
			if (hs400)
				p->hs400_delay = (p->hs400_delay & ~mask) | (phase << 8);
		}
	}
	sdhci_writel(host, p->hs200_delay, R11_DLL_DELAY);
	dev_info(mmc_dev(host->mmc), "R11P1 CMD21 window=%u/%u hs400=%u delay=%08x ret=%d\n",
		 best, period, hs400, p->hs200_delay, ret);
	return ret;
}

static u32 r11p1_delay(struct device *dev, const char *prop)
{
	u32 d[4];

	if (of_property_read_u32_array(dev->of_node, prop, d, 4))
		return 0;
	return d[0] | (d[1] << 8) | (d[2] << 16) | (d[3] << 24);
}

static int r11p1_voltage(struct mmc_host *mmc, struct mmc_ios *ios)
{
	/* Fixed 1.8 V VCCQ; the legacy enumeration starts at nominal 3.3 V. */
	if (ios->signal_voltage == MMC_SIGNAL_VOLTAGE_180 &&
	    (mmc->caps & MMC_CAP_1_8V_DDR))
		return 0;
	return ios->signal_voltage == MMC_SIGNAL_VOLTAGE_330 ? 0 : -EOPNOTSUPP;
}
static bool r11p1_command_allowed(struct mmc_command *cmd)
{
	u32 index, value;
	if (!cmd)
		return true;
	switch (cmd->opcode) {
	case MMC_GO_IDLE_STATE:
	case MMC_SEND_OP_COND:
	case MMC_ALL_SEND_CID:
	case MMC_SET_RELATIVE_ADDR:
	case MMC_SELECT_CARD:
	case MMC_SEND_EXT_CSD:
	case MMC_SEND_CSD:
	case MMC_STOP_TRANSMISSION:
	case MMC_SEND_STATUS:
	case MMC_SET_BLOCKLEN:
	case MMC_READ_SINGLE_BLOCK:
	case MMC_READ_MULTIPLE_BLOCK:
		return true;
	case MMC_SET_BLOCK_COUNT:
		return !(cmd->arg & 0xffff0000U);
	case MMC_SWITCH:
		index = (cmd->arg >> 16) & 0xff;
		value = (cmd->arg >> 8) & 0xff;
		/* Only volatile bus-width/timing changes used by legacy enumeration.
   * Keep one-bit legacy timing in this diagnostic DT. Reject all other
   * EXT_CSD changes, including partition config, cache and sanitize.
   */
		return !(cmd->arg & 0xfc0000f8U) &&
		(cmd->arg & 7) == EXT_CSD_CMD_SET_NORMAL &&
		((cmd->arg >> 24) & 3) == MMC_SWITCH_MODE_WRITE_BYTE &&
	((index == EXT_CSD_BUS_WIDTH && value == EXT_CSD_BUS_WIDTH_1) ||
	(index == EXT_CSD_HS_TIMING && value == EXT_CSD_TIMING_BC));
	default:
		return false;
	}
}
static void r11p1_request(struct mmc_host *mmc, struct mmc_request *mrq)
{
	if (!TO_SPRD_HOST((struct sdhci_host *)mmc_priv(mmc))->normal_rw &&
	    ((mrq->data && (mrq->data->flags & MMC_DATA_WRITE)) ||
	!r11p1_command_allowed(mrq->cmd) ||
	!r11p1_command_allowed(mrq->sbc) ||
	!r11p1_command_allowed(mrq->stop))) {
		dev_warn_ratelimited(mmc_dev(mmc), "R11P1 diagnostic rejected CMD%u arg=%08x\n",
	mrq->cmd->opcode, mrq->cmd->arg);
		mrq->cmd->error = -EROFS;
		if (mrq->data) {
			mrq->data->error = -EROFS;
			mrq->data->bytes_xfered = 0;
		}
		mmc_request_done(mmc, mrq);
		return;
	}
	if (mrq->cmd->opcode == MMC_SEND_EXT_CSD && mrq->data) {
		struct sdhci_host *host = mmc_priv(mmc);
		struct r11p1_host *p = TO_SPRD_HOST(host);

		p->trace_ext_csd = p->ext_csd_logs < 4;
		p->ext_csd_words = 0;
		p->ext_csd_irqs = 0;
		p->ext_csd_ready = 0;
		p->ext_csd_dma = false;
	}
	sdhci_request(mmc, mrq);
}
/* Observe the original IRQ mask before generic SDHCI acknowledges it. */
static u32 r11p1_irq(struct sdhci_host *host, u32 intmask)
{
	struct r11p1_host *p = TO_SPRD_HOST(host);

	/* Capture before the core resets the data path; never log payloads. */
	if ((intmask & SDHCI_INT_ADMA_ERROR) && host->data && host->data_cmd)
		dev_err_ratelimited(mmc_dev(host->mmc),
			"R11P1 ADMA: cmd=%u blocks=%u blksz=%u sbc=%08x count32=%08x trns=%04x ctrl2=%04x adma_err=%02x\n",
			host->data_cmd->opcode, host->data->blocks,
			host->data->blksz,
			host->data_cmd->mrq->sbc ? host->data_cmd->mrq->sbc->arg : 0,
			sdhci_readl(host, SDHCI_32BIT_BLK_CNT),
			sdhci_readw(host, SDHCI_TRANSFER_MODE),
			sdhci_readw(host, SDHCI_HOST_CONTROL2),
			sdhci_readb(host, SDHCI_ADMA_ERROR));

	if (p->trace_ext_csd && host->data) {
		p->ext_csd_dma |= !!(host->flags & SDHCI_REQ_USE_DMA);
		p->ext_csd_irqs |= intmask;
		p->ext_csd_ready |= sdhci_readl(host, SDHCI_PRESENT_STATE);
	}
	return intmask;
}

static void r11p1_request_done(struct sdhci_host *host, struct mmc_request *mrq)
{
	struct r11p1_host *p = TO_SPRD_HOST(host);
	struct mmc_data *data = mrq->data;

	if (mrq->cmd->opcode == MMC_SEND_EXT_CSD && data && p->trace_ext_csd) {
		p->trace_ext_csd = false;
		p->ext_csd_logs++;
		dev_info(mmc_dev(host->mmc),
			 "EXT_CSD DMA: used=%u mode=ADMA2-32 ctrl2=%04x adma_err=%02x desc=%u actual_clk=%u\n",
			 p->ext_csd_dma, sdhci_readw(host, SDHCI_HOST_CONTROL2),
			 sdhci_readb(host, SDHCI_ADMA_ERROR), host->desc_sz,
			 host->mmc->actual_clock);
		dev_info(mmc_dev(host->mmc),
			 "CMD%u blksz=%u blocks=%u bytes=%u cmd_err=%d data_err=%d fifo32=%u irq_or=%08x present_or=%08x size=%04x count16=%04x count32=%08x trns=%04x ctrl=%02x\n",
			 mrq->cmd->opcode, data->blksz, data->blocks,
			 data->bytes_xfered, mrq->cmd->error, data->error,
			 p->ext_csd_words, p->ext_csd_irqs, p->ext_csd_ready,
			 sdhci_readw(host, SDHCI_BLOCK_SIZE),
			 sdhci_readw(host, SDHCI_BLOCK_COUNT),
			 sdhci_readl(host, SDHCI_32BIT_BLK_CNT),
			 sdhci_readw(host, SDHCI_TRANSFER_MODE),
			 sdhci_readb(host, SDHCI_HOST_CONTROL));
	}
	mmc_request_done(host->mmc, mrq);
}
/* Use standard DMA API addresses and coherent ADMA tables in the core.
 * A 32-bit mask is an allocation/mapping constraint, not a physical-address
 * assumption. Fail setup if this DMA aperture is unavailable.
 */
static int r11p1_dma_mask(struct sdhci_host *host)
{
	struct device *dev = mmc_dev(host->mmc);

	/* Same persistent mask storage as sdhci-sprd; platforms without
	 * an initialized dma_mask still need a valid pointer for the API.
	 */
	if (!dev->dma_mask) {
		host->dma_mask = DMA_BIT_MASK(32);
		dev->dma_mask = &host->dma_mask;
	}
	return dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
}

static const struct sdhci_ops r11p1_ops = {
	.set_dma_mask = r11p1_dma_mask,
	.irq = r11p1_irq,
	.request_done = r11p1_request_done,
	.read_l = sdhci_sprd_readl,
	.write_l = sdhci_sprd_writel,
	.write_w = sdhci_sprd_writew,
	.write_b = sdhci_sprd_writeb,
	.set_clock = r11p1_clock,
	.set_power = r11p1_power,
	.get_max_clock = r11p1_max_clock,
	.get_min_clock = r11p1_min_clock,
	.set_bus_width = r11p1_bus_width,
	.reset = sdhci_reset,
	.set_uhs_signaling = r11p1_signaling,
	.platform_execute_tuning = r11p1_tune,
	.get_ro = r11p1_ro,
	.get_max_timeout_count = r11p1_timeout,
};
static const struct sdhci_pltfm_data r11p1_data = {
	.ops = &r11p1_ops,
	.quirks = SDHCI_QUIRK_BROKEN_CARD_DETECTION |
	SDHCI_QUIRK_FORCE_1_BIT_DATA |
	SDHCI_QUIRK_DATA_TIMEOUT_USES_SDCLK |
	SDHCI_QUIRK_BROKEN_DMA | SDHCI_QUIRK_NO_ENDATTR_IN_NOPDESC,
	.quirks2 = SDHCI_QUIRK2_NO_PIO | SDHCI_QUIRK2_BROKEN_64_BIT_DMA |
	/* R11P1 shares ARGUMENT2 with its 32-bit block counter at 0x00.
	 * Generic Auto CMD23 writes the whole SBC argument there, including
	 * REL_WR (bit 31), corrupting the transfer count. Send CMD23 explicitly
	 * so reliable/data-tag flags reach the card without changing the count.
	 */
	SDHCI_QUIRK2_ACMD23_BROKEN | SDHCI_QUIRK2_USE_32BIT_BLK_CNT |
	SDHCI_QUIRK2_PRESET_VALUE_BROKEN,
};
static int r11p1_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct sdhci_host *host;
	struct r11p1_host *p;
	int ret;
	bool normal_rw = of_property_read_bool(dev->of_node, "sprd,legacy-mmc-rw");
	bool diagnostic_ro = of_property_read_bool(dev->of_node,
						 "sprd,diagnostic-pio-read-only");

	if (normal_rw == diagnostic_ro ||
	    !of_property_read_bool(dev->of_node, "sprd,preserve-boot-power"))
		return dev_err_probe(dev, -EINVAL,
			"select exactly one legacy RW/diagnostic RO mode and preserve power\n");
	if (of_find_property(dev->of_node, "vmmc-supply", NULL) ||
	of_find_property(dev->of_node, "vqmmc-supply", NULL) ||
	of_find_property(dev->of_node, "pinctrl-0", NULL))
		return dev_err_probe(dev, -EINVAL, "supply/pinctrl control not implemented in diagnostic\n");
	host = sdhci_pltfm_init(pdev, &r11p1_data, sizeof(*p));
	if (IS_ERR(host))
		return PTR_ERR(host);
	p = TO_SPRD_HOST(host);
	p->normal_rw = normal_rw;
	p->mux = devm_clk_get(dev, "sdio_clk");
	if (IS_ERR(p->mux)) {
		ret = PTR_ERR(p->mux);
		goto free;
	}
	p->source = devm_clk_get(dev, "sdio_clk_source");
	if (IS_ERR(p->source)) {
		ret = PTR_ERR(p->source);
		goto free;
	}
	p->enable = devm_clk_get(dev, "sdio_ahb_enable");
	if (IS_ERR(p->enable)) {
		ret = PTR_ERR(p->enable);
		goto free;
	}
	ret = clk_set_parent(p->mux, p->source);
	if (ret)
		goto free;
	ret = clk_prepare_enable(p->enable);
	if (ret)
		goto free;
	ret = clk_prepare_enable(p->mux);
	if (ret)
		goto disable_bus;
	p->base_rate = clk_get_rate(p->mux);
	if (!p->base_rate || p->base_rate > UINT_MAX) {
		ret = -EINVAL;
		dev_err(dev, "invalid real mux rate %lu; no 26MHz fallback\n", p->base_rate);
		goto disable_mux;
	}
	ret = mmc_of_parse(host->mmc);
	if (ret)
		goto disable_mux;
	/* Constrain DT as well as capability registers, before core setup. */
	if (normal_rw) {
		host->quirks &= ~SDHCI_QUIRK_FORCE_1_BIT_DATA;
		p->hs_delay = r11p1_delay(dev, "sprd,mmchs-dly");
		p->ddr_delay = r11p1_delay(dev, "sprd,ddr52-dly");
		p->hs200_delay = r11p1_delay(dev, "sprd,hs200-dly");
		p->hs400_delay = r11p1_delay(dev, "sprd,hs400-dly");
	} else {
		host->mmc->caps = MMC_CAP_NONREMOVABLE;
		host->mmc->caps2 = 0;
		host->mmc->f_max = 25000000;
	}
	host->mmc->caps2 |= MMC_CAP2_NO_SD | MMC_CAP2_NO_SDIO | MMC_CAP2_BOOTPART_NOACC;
	host->mmc->f_max = min_t(unsigned long, host->mmc->f_max, p->base_rate / 2);
	host->mmc->ocr_avail = MMC_VDD_29_30 | MMC_VDD_30_31;
	host->mmc_host_ops.request = r11p1_request;
	host->mmc_host_ops.request_atomic = NULL;
	host->mmc_host_ops.start_signal_voltage_switch = r11p1_voltage;
	sdhci_enable_v4_mode(host);
	sdhci_read_caps(host);
	/* enable_v4_mode() can return early when boot firmware left V4 set. */
	sdhci_writew(host, sdhci_readw(host, SDHCI_HOST_CONTROL2),
		     SDHCI_HOST_CONTROL2);
	host->caps &= ~(SDHCI_CAN_DO_SDMA | SDHCI_CAN_DO_ADMA1 |
	SDHCI_CAN_DO_HISPD |
	SDHCI_CAN_64BIT | SDHCI_CAN_64BIT_V4);
	if (!normal_rw)
		host->caps &= ~SDHCI_CAN_DO_8BIT;
	if (host->version < SDHCI_SPEC_400 ||
	    !(host->caps & SDHCI_CAN_DO_ADMA2)) {
		ret = -ENODEV;
		dev_err(dev, "R11P1 requires spec4 ADMA2; no PIO fallback\n");
		goto disable_mux;
	}
	host->caps1 = 0;
	dev_warn(dev, "experimental R11P1 ADMA2-32 %s: mux=%lu source=%lu max=%u; "
	"SC2730 vddemmccore and pinmux retained; no power recovery\n",
	normal_rw ? "MMC RW" : "diagnostic RO",
	p->base_rate, clk_get_rate(p->source), host->mmc->f_max);
	dev_info(dev, "version=%04x caps=%08x ctrl2=%04x reset=%02x busy=%08x power=%02x present=%08x\n",
	sdhci_readw(host, SDHCI_HOST_VERSION), host->caps,
	sdhci_readw(host, SDHCI_HOST_CONTROL2),
	sdhci_readb(host, SDHCI_SOFTWARE_RESET),
	sdhci_readl(host, SDHCI_SPRD_REG_32_BUSY_POSI),
	sdhci_readb(host, SDHCI_POWER_CONTROL),
	sdhci_readl(host, SDHCI_PRESENT_STATE));
	ret = sdhci_setup_host(host);
	if (ret)
		goto disable_mux;
	/* Core may degrade to PIO on DMA mask/table allocation failure.
	 * Check before __sdhci_add_host() starts enumeration.
	 */
	if (!(host->flags & SDHCI_USE_ADMA) ||
	    (host->flags & (SDHCI_USE_SDMA | SDHCI_USE_64_BIT_DMA)) ||
	    !host->adma_table ||
	    !(sdhci_readw(host, SDHCI_HOST_CONTROL2) & SDHCI_CTRL_V4_MODE)) {
		dev_err(dev, "ADMA2-32/V4 setup failed; no PIO fallback\n");
		sdhci_cleanup_host(host);
		ret = -EIO;
		goto disable_mux;
	}
	dev_info(dev, "DMA ready: ADMA2-32 desc=%u ctrl2=%04x flags=%08x\n",
		 host->desc_sz, sdhci_readw(host, SDHCI_HOST_CONTROL2),
		 host->flags);
	ret = __sdhci_add_host(host);
	if (ret)
		sdhci_cleanup_host(host);
	if (!ret)
		return 0;
disable_mux:
	clk_disable_unprepare(p->mux);
disable_bus:
	clk_disable_unprepare(p->enable);
free:
	/* Host allocation is managed by the current SDHCI core. */
	return dev_err_probe(dev, ret, "R11P1 diagnostic probe failed\n");
}
static void r11p1_remove(struct platform_device *pdev)
{
	struct sdhci_host *host = platform_get_drvdata(pdev);
	struct r11p1_host *p = TO_SPRD_HOST(host);
	sdhci_remove_host(host, 0);
	clk_disable_unprepare(p->mux);
	clk_disable_unprepare(p->enable);
	/* Host allocation is managed by the current SDHCI core. */
}
static const struct of_device_id r11p1_match[] = {
	{ .compatible = "sprd,sdhc-r11p1" }, { }
};
MODULE_DEVICE_TABLE(of, r11p1_match);
static struct platform_driver r11p1_driver = {
	.probe = r11p1_probe,
	.remove = r11p1_remove,
	.driver = { .name = "sdhci-sprd-r11p1-ro", .of_match_table = r11p1_match },
};
module_platform_driver(r11p1_driver);
MODULE_DESCRIPTION("R11P1 experimental ADMA32 legacy MMC");
MODULE_LICENSE("GPL");
