/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef __PHY_SPRD_SHARKL5_H__
#define __PHY_SPRD_SHARKL5_H__
#include <linux/regmap.h>
struct sharkl5_dphy {
	struct regmap *testmap;
	unsigned int rate_khz;
};
int sharkl5_dphy_pll_config(struct sharkl5_dphy *ctx);
int sharkl5_dphy_timing_config(struct sharkl5_dphy *ctx);
#endif
