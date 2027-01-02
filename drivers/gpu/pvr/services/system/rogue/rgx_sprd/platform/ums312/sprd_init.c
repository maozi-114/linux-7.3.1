/*!
@Title          System Configuration
@Copyright      Copyright (c) Imagination Technologies Ltd. All Rights Reserved
@License        Dual MIT/GPLv2

The contents of this file are subject to the MIT license as set out below.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

Alternatively, the contents of this file may be used under the terms of
the GNU General Public License Version 2 ("GPL") in which case the provisions
of GPL are applicable instead of those above.

If you wish to allow use of your version of this file only under the terms of
GPL, and not to allow others to use your version of this file under the terms
of the MIT license, indicate your decision by deleting the provisions above
and replace them with the notice and other provisions required by GPL as set
out in the file called "GPL-COPYING" included in this distribution. If you do
not delete the provisions above, a recipient may use your version of this file
under the terms of either the MIT license or GPL.

This License is also included in this distribution in the file called
"MIT-COPYING".

EXCEPT AS OTHERWISE STATED IN A NEGOTIATED AGREEMENT: (A) THE SOFTWARE IS
PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
PURPOSE AND NONINFRINGEMENT; AND (B) IN NO EVENT SHALL THE AUTHORS OR
COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER
IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
@Description    System Configuration functions
*/

/* UMS312/SharkL5 hardware operating points from the shipping DT. */
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/mfd/syscon.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/regulator/consumer.h>
#include <linux/delay.h>
#include "pvrsrv_device.h"
#include "rgxdevice.h"
#include "sysconfig.h"
#include "sysinfo.h"
#include "sprd_init.h"
/* Keep the GPU awake across two 60 Hz frame intervals, including jitter. */
#define SYS_RGX_ACTIVE_POWER_LATENCY_MS 40

struct ums312_power_reg {
 struct regmap *map;
 u32 offset, mask;
};
static struct {
 struct device *dev;
 struct clk *clocks[9];
 struct regulator *supply;
 struct ums312_power_reg top, dust, automatic;
 struct ums312_power_reg dvfs, qos;
 u32 index, khz;
 bool powered;
} gpu;

static int power_reg_get(struct device *dev, const char *name,
                         struct ums312_power_reg *reg)
{
 struct device_node *np = dev->of_node, *provider;
 u32 phandle;
 int i = of_property_match_string(np, "syscon-names", name);
 if (i < 0) return i;
 if (of_property_read_u32_index(np, "syscons", i * 3, &phandle) ||
     of_property_read_u32_index(np, "syscons", i * 3 + 1, &reg->offset) ||
     of_property_read_u32_index(np, "syscons", i * 3 + 2, &reg->mask) ||
     !reg->mask || (reg->offset & 3)) return -EINVAL;
 provider = of_find_node_by_phandle(phandle);
 if (!provider) return -ENODEV;
 reg->map = syscon_node_to_regmap(provider);
 of_node_put(provider);
 return PTR_ERR_OR_ZERO(reg->map);
}

static int power_update(struct ums312_power_reg *reg, bool set)
{
 return regmap_update_bits(reg->map, reg->offset, reg->mask,
                           set ? reg->mask : 0);
}

static int power_on(struct device *dev)
{
 int err, rollback, i;
 if (gpu.powered) return 0;
 /* DCDC_MODEM is shared. The driver never disables this supply. */
 err = regulator_is_enabled(gpu.supply);
 if (err <= 0) return err < 0 ? err : -EIO;
 err = power_update(&gpu.top, false);
 if (err) goto supply_off;
 err = power_update(&gpu.dust, false);
 if (err) goto top_off;
 err = power_update(&gpu.automatic, true);
 if (err) goto dust_off;
 /* Enable PLL sources before the consumer clocks. */
 udelay(100);
 for (i = 6; i < ARRAY_SIZE(gpu.clocks); i++) {
  err = clk_prepare_enable(gpu.clocks[i]);
  if (err) goto sources_off;
 }
 for (i = 0; i < 6; i++) {
  err = clk_prepare_enable(gpu.clocks[i]);
  if (err) goto clocks_off;
 }
 udelay(200);
 /* The index register alone leaves both muxes at 384 MHz on UWS6152.
  * Use SharkL5's software clock path, after the OPP voltage vote. */
 err = clk_set_parent(gpu.clocks[2], gpu.clocks[6]);
 if (err) goto clocks_off;
 err = clk_set_parent(gpu.clocks[4], gpu.clocks[6]);
 if (err) goto clocks_off;
 err = clk_set_parent(gpu.clocks[4], gpu.clocks[6 + gpu.index]);
 if (err) goto clocks_off;
 err = clk_set_parent(gpu.clocks[2], gpu.clocks[6 + gpu.index]);
 if (err) goto clocks_off;
 /* Select manual QoS, AW/AR thresholds 15 and priorities 6. */
 err = regmap_update_bits(gpu.qos.map, gpu.qos.offset, gpu.qos.mask, 0x1ff66);
 if (err) goto clocks_off;
 gpu.powered = true;
 return 0;
clocks_off:
 while (i--) clk_disable_unprepare(gpu.clocks[i]);
 i = ARRAY_SIZE(gpu.clocks);
sources_off:
 while (i > 6) clk_disable_unprepare(gpu.clocks[--i]);
 rollback = power_update(&gpu.automatic, false);
 if (rollback) dev_err(dev, "GPU rollback auto failed: %d\n", rollback);
dust_off:
 rollback = power_update(&gpu.dust, true);
 if (rollback) dev_err(dev, "GPU rollback dust failed: %d\n", rollback);
top_off:
 rollback = power_update(&gpu.top, true);
 if (rollback) dev_err(dev, "GPU rollback top failed: %d\n", rollback);
supply_off:
 return err;
}

static int power_off(void)
{
 int i, err, ret = 0;
 if (!gpu.powered) return 0;
 clk_set_parent(gpu.clocks[2], gpu.clocks[6]);
 clk_set_parent(gpu.clocks[4], gpu.clocks[6]);
 for (i = 5; i >= 0; i--)
  clk_disable_unprepare(gpu.clocks[i]);
 for (i = ARRAY_SIZE(gpu.clocks) - 1; i >= 6; i--)
  clk_disable_unprepare(gpu.clocks[i]);
 err = power_update(&gpu.top, true);
 if (err) ret = err;
 err = power_update(&gpu.dust, true);
 if (err && !ret) ret = err;
 err = power_update(&gpu.automatic, false);
 if (err && !ret) ret = err;
 if (!ret) gpu.powered = false;
 return ret;
}

static PVRSRV_ERROR pre_power(IMG_HANDLE data, PVRSRV_DEV_POWER_STATE next,
 PVRSRV_DEV_POWER_STATE previous, IMG_BOOL forced)
{
 if (next == PVRSRV_DEV_POWER_STATE_ON && next != previous && power_on(gpu.dev))
  return PVRSRV_ERROR_DEVICE_POWER_CHANGE_FAILURE;
 return PVRSRV_OK;
}
static PVRSRV_ERROR post_power(IMG_HANDLE data, PVRSRV_DEV_POWER_STATE next,
 PVRSRV_DEV_POWER_STATE previous, IMG_BOOL forced)
{
 if (next == PVRSRV_DEV_POWER_STATE_OFF && next != previous && power_off())
  return PVRSRV_ERROR_DEVICE_POWER_CHANGE_FAILURE;
 return PVRSRV_OK;
}

PVRSRV_ERROR RgxSprdInit(PVRSRV_DEVICE_CONFIG *config,
 RGX_TIMING_INFORMATION *timing, void *osdev)
{
 struct device *dev = osdev;
 struct platform_device *pdev = to_platform_device(dev);
 struct resource *res;
 unsigned long rate;
 int i, err;
 if (gpu.dev) return PVRSRV_ERROR_INVALID_DEVICE;
 if (!dev->of_node) return PVRSRV_ERROR_INVALID_DEVICE;
 res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
 if (!res || resource_size(res) != SZ_1M) return PVRSRV_ERROR_INVALID_DEVICE;
 config->sRegsCpuPBase.uiAddr = res->start;
 config->ui32RegsSize = resource_size(res);
 err = platform_get_irq(pdev, 0);
 if (err < 0) goto fail;
 config->ui32IRQ = err;
 config->eCacheSnoopingMode = PVRSRV_DEVICE_SNOOP_NONE;
 /* HW has 36-bit addressing, and no GPU IOMMU in the original DT. */
 err = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(36));
 if (err) goto fail;
 gpu.supply = devm_regulator_get(dev, "gpu");
 if (IS_ERR(gpu.supply)) { err = PTR_ERR(gpu.supply); goto fail; }
 /* Vendor DT indices: gpu-i, core gate, core, mem gate, mem, sys gate. */
 for (i = 0; i < ARRAY_SIZE(gpu.clocks); i++) {
  /* No clock-names exist in the legacy DT: acquire by index. */
  gpu.clocks[i] = of_clk_get(dev->of_node, i);
  if (IS_ERR(gpu.clocks[i])) { err = PTR_ERR(gpu.clocks[i]); goto clocks_put; }
 }
 err = power_reg_get(dev, "top_force_shutdown", &gpu.top);
 if (err) goto clocks_put;
 err = power_reg_get(dev, "rgx_dust_force_shutdown", &gpu.dust);
 if (err) goto clocks_put;
 err = power_reg_get(dev, "rgx_dust_auto_shutdown", &gpu.automatic);
 if (err) goto clocks_put;
 err = power_reg_get(dev, "dvfs_index_cfg", &gpu.dvfs);
 if (err) goto clocks_put;
 err = power_reg_get(dev, "gpu_qos", &gpu.qos);
 if (err) goto clocks_put;
 err = of_property_read_u32(dev->of_node, "sprd,dvfs-range-max", &gpu.index);
 if (err) goto clocks_put;
 err = of_property_read_u32_index(dev->of_node, "sprd,dvfs-khz", gpu.index, &gpu.khz);
 if (err) goto clocks_put;
 if (gpu.index >= ARRAY_SIZE(gpu.clocks) - 6) { err = -EINVAL; goto clocks_put; }
 /* The shipping 512 and 614.4 MHz OPPs both require 750 mV. Keep a
  * minimum vote while bound; never lower a higher modem voltage. */
 if (gpu.index && regulator_get_voltage(gpu.supply) < 750000) {
  err = regulator_set_voltage(gpu.supply, 750000, 1596875);
  if (err || regulator_get_voltage(gpu.supply) < 750000) {
   dev_warn(dev, "GPU voltage vote unavailable (%d); using 384 MHz\n", err);
   gpu.index = 0;
   gpu.khz = 384000;
  }
 }
 rate = (unsigned long)gpu.khz * 1000;
 if (!rate || rate > U32_MAX) { err = -EINVAL; goto clocks_put; }
 timing->ui32CoreClockSpeed = rate;
 timing->bEnableActivePM = IMG_TRUE;
 timing->bEnableRDPowIsland = IMG_TRUE;
 timing->ui32ActivePMLatencyms = SYS_RGX_ACTIVE_POWER_LATENCY_MS;
 config->pfnPrePowerState = pre_power;
 config->pfnPostPowerState = post_power;
 err = power_on(dev);
 if (err) goto clocks_put;
 dev_info(dev, "GPU OPP %u (%u kHz), rail %d uV, core %lu mem %lu Hz\n",
          gpu.index, gpu.khz, regulator_get_voltage(gpu.supply),
          clk_get_rate(gpu.clocks[2]), clk_get_rate(gpu.clocks[4]));
 gpu.dev = dev;
 return PVRSRV_OK;
clocks_put:
 while (i--) clk_put(gpu.clocks[i]);
fail:
 dev_err(dev, "GPU platform resources/power failed: %d\n", err);
 return err == -EPROBE_DEFER ? PVRSRV_ERROR_PROBE_DEFER :
        PVRSRV_ERROR_INIT_FAILURE;
}

/* Timer-correlation diagnostic hook. Read only documented DT resources;
 * never copy Sharkl3 status registers or fatal BUG_ONs onto Sharkl5. */
void CheckGpuPowClkState(PVRSRV_DEVICE_NODE *psDeviceNode);
void CheckGpuPowClkState(PVRSRV_DEVICE_NODE *psDeviceNode)
{
 unsigned int top, dust;
 int err;
 (void)psDeviceNode;
 if (!gpu.dev) return;
 if (!gpu.powered) {
  dev_warn_ratelimited(gpu.dev, "GPU timer correlation while platform is powered off\n");
  return;
 }
 err = regmap_read(gpu.top.map, gpu.top.offset, &top);
 if (err) {
  dev_warn_ratelimited(gpu.dev, "GPU top power read failed: %d\n", err);
  return;
 }
 err = regmap_read(gpu.dust.map, gpu.dust.offset, &dust);
 if (err) {
  dev_warn_ratelimited(gpu.dev, "GPU dust power read failed: %d\n", err);
  return;
 }
 if ((top & gpu.top.mask) || (dust & gpu.dust.mask))
  dev_warn_ratelimited(gpu.dev, "GPU force shutdown asserted: top=%#x dust=%#x\n", top, dust);
}

void RgxSprdDeInit(void)
{
 int i;
 if (!gpu.dev) return;
 if (power_off()) dev_err(gpu.dev, "GPU power-off failed\n");
 for (i = 0; i < ARRAY_SIZE(gpu.clocks); i++) clk_put(gpu.clocks[i]);
 gpu.dev = NULL;
}
