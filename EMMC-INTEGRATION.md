# eMMC recovery 集成审查

远端基线由 Git API 核实为 `788b3e7f04690d96e4a01ffb87ad1c40f6c7a46e`（含 watchdog）。集成以该提交 tree 为 GitData base_tree，只有 MMC core、独立 host 驱动、host Kconfig/Makefile、recovery DTS、新 eMMC dtsi、最后合并的 config、ci/build.sh、ci/verify-recovery.py 和本文进入白名单。没有使用本地旧 linux HEAD 覆盖远端；入口、PMIC、watchdog 源码保留。

## 实际审查及修复

原候选在 EXT_CSD 解析后以约 22 行分支提前成功返回，跳过时序选择、总线设置、wp group 与初始化末尾状态。现改为保留正常 mmc_init_card 流程，只对显式 diagnostic compatible/property 的 host 跳过 ERASE_GROUP_DEF、POWER_OFF_NOTIFICATION、HPI、CACHE_CTRL 可选配置；保留 mmc_select_timing、总线宽度选择、正常收尾与错误释放路径。正常 EXT_CSD 配置属于设备初始化，不是用户数据破坏。诊断仍拒绝残留非 user partition 并标记 card readonly；普通 host 不受影响。

枚举白名单保留 CMD0/1/2/3/7/8/9/13/16/17/18/12，允许 CMD23 普通块计数，拒绝其可靠写等高位。CMD6 只允许 write-byte、normal command set、无保留位且 BUS_WIDTH=1-bit 或 HS_TIMING=legacy；未开放其他 EXT_CSD 写。移除无必要 HS200 tuning CMD21。所有携带 MMC_DATA_WRITE 的请求被拒绝。拒绝发生在进入 sdhci_request、获取 host 锁及启动命令/数据 timer 前，以 cmd/data=-EROFS、bytes_xfered=0 调用 mmc_request_done 一次；不存在遗留 host mrq 或 timer 需要清理。request_atomic=NULL，CQE/HSQ 禁用。合法请求继续使用通用 SDHCI 锁、完成、软硬件超时路径。

修复通用 sdhci_set_bus_width 在已清除 8-bit capability 后不会清遗留 SDHCI_CTRL_8BITBUS 的问题：独立回调始终同时清 4-bit/8-bit，保证 host 一位总线。进一步修复 sdhci_setup_host 会无条件重新加入 MMC_CAP_4_BIT_DATA 的缺陷：加入 SDHCI_QUIRK_FORCE_1_BIT_DATA，使正常 core 不会尝试4-bit CMD6，避免与过滤策略冲突。分频改为 64-bit 中间量的一次向上取整，避免截断中间值低估分频；div0=source/2，其他=source/(4*div)，最大1023。实际 mux rate 来自 clk_get_rate，不伪造26MHz；1536MHz 源对应400kHz/div960、25MHz请求实际24MHz/div16。

保留 R11P1 spec4.00 的0x06写重定向0x00、32-bit完整写；spec>=4.10 的通用0x00 writew 同样转32-bit，块数上限65535。软件复位始终保留0x2f bit3 RST_N，不启用硬复位。电源回调不写 SDHCI power 或 SC2730；probe 新增实际 POWER_CONTROL/PRESENT_STATE 寄存器读回日志，同时记录version/ctrl2/reset/busy。该读回只反映控制器状态，不冒充SC2730电压实测。

## DT、配置与 CI

最新主 recovery DTS 直接追加 eMMC dtsi，复用 AP mux/APAPB gate/ext-26m；新增真实 PMU/G3 PLL 依赖，没有与现有 PMIC AON syscon/gate 重复。完整保留全部 RAM/reserved-memory、ADI/hwlock、watchdog。DTC 返回0，现存 memory单位名、warmboot单位名及 clock/syscon拓扑警告仍在，不声称schema通过。

ci/configs/recovery-emmc-ro.config 最后合并，启用内建 BLOCK/MMC/MMC_BLOCK/SDHCI/PLTFM/IO_ACCESSORS/独立驱动/GPT/REGULATOR，DTB 固定仓库内 `board/uws6152-recovery.dtb`。verify 删除 BLOCK/MMC 关闭断言，要求实际内建配置、嵌入DTB字节、eMMC reg/IRQ/时钟phandle与真实provider/只读属性/一位25MHz及 watchdog，链接符号包括 r11p1_probe/mmc_init_card。ccache workflow和缓存恢复/保存策略保留。提交消息带 [remote-recovery]，只 dispatch profile=recovery、benchmark=false 一次，避免push重复构建。

本地仅运行 DTC、ARM64 host/core小对象验证、实际DT属性与保留节点比较；两个对象编译返回0且无诊断。没有本地完整 Image 编译。完整链接与镜像验证交由 GitHub Actions，最终 run/commit/artifact 与真实结论将在本地交付报告补充；本文提交时尚未执行该次远端构建。

## 未决硬件局限

PIO ready/SDHCI buffer 读取尚未在硬件证实，原厂路径使用DMA；即使 CI 成功也不代表 CMD1/CID/CSD/EXT_CSD/GPT 已在设备读取成功。SC2730 vddemmccore、I/O电压、pinmux、可选gate依赖bootloader保留；没有真实供电控制、断电恢复、高速、DMA或正常写入支持。POWER_CONTROL日志不是PMIC供电实测。诊断 profile 不能恢复 TWRP /cache 可写或日志落盘；后续完整适配仍需正常初始化、真实regulator/供电及读写验证。

没有刷机、写任何分区或misc、重启、改vendor。已部署的捕获rc与early-init宽容设置保持现状。凭据只在进程内读取，未输出或提交。
