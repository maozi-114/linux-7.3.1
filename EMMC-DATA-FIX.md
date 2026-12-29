# R11P1 EXT_CSD 数据路径修复

基线：远端 `4043a15ff93805ecea0836b1af0de6c324a2a5db`。通过现有 GitHub API 只读获取该 SHA 的驱动、sdhci.c、sdhci.h、mmc.c 和现代 sdhci-sprd.c；未使用工作树 HEAD 代替权威基线。独立补丁：`data-fix/emmc-data-fix.patch`，SHA256 `d768aab071cbfde84b6d82a488e9d9988cbe1d1870e284e4c1cdeeb244e4bfab`。

## 结论与证据边界

当前不能继续把 PIO 视为可用方案，也不能绕过 DATA_AVAILABLE 强读 FIFO。4043a15f 实机 CMD8 的 `fifo32=0`、`irq_or=00000003` 和无 bit11 的 `present_or=01f002f6`，结合 `trns=0013`（无 DMA bit）及 `ctrl=00`，证明请求只获得命令/数据结束，没有执行 FIFO 搬运。SDHCI 核心在 DATA_END 后以 blocks*blksz 填写 bytes_xfered，因此日志中的 bytes=512 不是数据真的进入内存的证明。EXT_CSD REV=0、SEC_COUNT=0 属于未搬运数据的后果，不能通过容量解析兜底修复。

这不能进一步证明硬件永远不支持 PIO，也不能唯一归因到 FIFO 硅实现；现有证据不足以建立可用 PIO 握手和完成规则。采用旧 BSP 明确实现、现代核心支持的 DMA 路径是有源码依据的最小方案。新驱动尚未实机启动，不能宣称已经恢复容量或 GPT。

旧源码位于 `/var/minis/shared/ksu-external-attempt/android_uws6152_4.14.98-test/drivers/mmc/host/`：

- sprd-sdhcr11.c:548-580：ADMA32 选择值 0x10，ADMA 地址写 0x58/0x5c；SDMA 使用独立路径。
- sprd-sdhcr11.c:649-665：spec>=4.00 使用 0x00 32 位块计数，数据命令只走 ADMA 或 SDMA，没有 PIO 数据分支。
- sprd-sdhcr11.c:352-382、2018-2039：存在 8 字节 ADMA32 描述符以及 16 字节 ADMA64 描述符，描述符/对齐缓冲由 dma_alloc_coherent 分配。
- sprd-sdhcr11.h:284-300、664-703、721-728：0x00 块计数、0x06 旧块计数、HOST_CONTROL2 bit13 地址宽度以及清除 bit10 扩展 ADMA 长度。
- 现代 sdhci-sprd.c 使用 sdhci_enable_v4_mode、USE_32BIT_BLK_CNT 和分阶段 setup_host/__sdhci_add_host，提供相同集成方式的参考。

## 实施方案

选择 ADMA2 32 位地址/8 字节描述符，禁用 SDMA 和 64 位 DMA。不改 MMC 容量解析代码。保留读 EXT_CSD 和 CMD17/CMD18 读扇区能力，写请求以及擦除、分区切换、缓存、sanitize 等命令仍由现有白名单拒绝。

为什么没有直接开启 SDMA：legacy SDMA 地址与 0x00 块计数重叠；V4 模式下核心才会把 SDMA 地址放到 0x58，SDMA64 还依赖 HOST_CONTROL2 bit13。ADMA 的描述符表地址本来就在 0x58，选择 ADMA32 能避开此地址/计数别名和额外的 SDMA64、bounce buffer 生命周期。旧 BSP 同时明确实现 ADMA32，不必假设所有内存物理地址低于 4 GiB。

寄存器处理：

1. 明确启用 V4，要求控制器版本>=4.00且报告 ADMA2 能力，不凭空伪造能力位。
2. 4.00 的核心旧 16 位计数入口重定向为完整 writel 到 0x00；4.10 的核心 0x00 writew 入口同样转为 writel。0x06 保持零，包括核心显式清零时，避免被重定向覆盖 0x00 的有效块数。
3. 所有 HOST_CONTROL2 写入清除 bit13 DMA64 和 bit10 扩展长度；单独覆盖引导程序已置 V4、核心早返回的情况。V4 bit12 保留。
4. 核心设置 HOST_CONTROL DMA select=ADMA32，TRANSFER_MODE DMA bit由标准 sdhci_prepare_dma/set_transfer_mode 生成。末描述符直接带 END，对齐旧 BSP 的终止方式。

DMA 内存/API：`set_dma_mask` 回调使用 `dma_set_mask_and_coherent(mmc_dev(host->mmc), DMA_BIT_MASK(32))`，仅在平台未提供 mask 指针时使用 host->dma_mask 的持久存储。32 位是 DMA 地址空间约束；分配失败就拒绝枚举，没有 virt_to_phys、page_to_phys 或固定物理地址。

描述符和对齐区继续由权威 SDHCI 核心 dma_alloc_coherent 分配；有效数据使用核心 dma_map_sg(DMA_FROM_DEVICE)、sg_dma_address/sg_dma_len 构造描述符。长度来自请求 SG，不把 512 字节请求假设为一整页；映射合并后的 sg_count 与原始 sg_len 的使用沿用核心规则。读回和未对齐 bounce 修正使用核心 dma_sync_sg_for_cpu 和 dma_unmap_sg；预映射请求继续由核心 post_req 负责解除映射，没有自定义重复同步或提前读取 DMA buffer。

失败必须显式结束：

- 将注册拆为 sdhci_setup_host 和 __sdhci_add_host，前者后检查 USE_ADMA、无 SDMA/64-bit、表指针非空和硬件 V4；mask/table 分配失败时 cleanup_host 并返回错误，在 mmc_start_host 开始枚举之前阻断 PIO 降级。
- 新增独立 quirk `SDHCI_QUIRK2_NO_PIO`（bit20）。核心准备数据后若没有 REQ_USE_DMA，停止尚未使用的 SG iterator，设置 cmd/data=-EIO、bytes=0，经 sdhci_finish_mrq 正常完成；位置在 ARGUMENT、TRANSFER_MODE 和 COMMAND 启动写入之前。其他主机未设置该 quirk，行为不变。

保留原有真实 mux/source/max 时钟日志、零实际源频率报错、低速采样/分频、25MHz 上限、1-bit legacy、只读和电源保留策略。没有修改 SC2730/PMIC、供电或 pinctrl。现有 DT 属性 `sprd,diagnostic-pio-read-only` 为兼容 4043a15f DTB 保留拼写，并在代码注释说明传输已改为 DMA-only；本补丁无 DTB 或 uevent 生命周期改动。

EXT_CSD 新日志仅输出 used、ADMA32 模式、ctrl2、adma_err、描述符大小及 actual_clk，保留原 fifo32/irq/count 日志，不输出数据字节、用户扇区内容或 DMA 地址。DMA 成功时 fifo32=0 是预期，不再以它判断搬运失败。

## 验证

已执行：

- `python3 data-fix/check.py`：驱动与修改后的 sdhci.c 两个 AArch64 relocatable 小对象编译成功，diagnostics 为空；使用 data-fix/new 的新头文件，避免意外引用旧 quirk 定义。未构建 Image。
- `git apply --check --whitespace=error-all ../emmc-data-fix.patch` 在 data-fix/base 成功。
- `python3 data-fix/regression.py`：提取实际 writew/命令过滤/request 函数编译运行，通过 4.00/4.10 计数宽度/偏移、0x06清零、DMA64/长度位清除、全部64个 opcode、256个 CMD6 index、CMD23 高位拒绝、写/SBC/stop 拒绝、EXT_CSD 只读转发。
- 同一回归提取实际核心 NO_PIO 失败分支：映射失败条件下恰好完成一次、EIO、零 bytes、没有命令启动；DMA 成功和无 quirk 的其他主机可继续。
- 静态检查：准备失败阻断位于命令 MMIO 前，ADMA 表检查位于注册/枚举前，无物理地址转换。

小对象 SHA256：

- sdhci-sprd-r11p1-ro.o：`1af6b82011e158f842bb9157316e5ce53f0450be4a6373db033775c75bd6cab4`。
- sdhci.o：`cd0672b77b89fa149436ae98822ed9c4bd4e7bc4a92d82b04632a4202602972e`。

主机桩测试无法证明硬件 DMA 寻址、总线握手或缓存一致性的实机结果；上述验证是对象编译和控制路径验证，不是实机通过。

## 集成与后续实机验收

对 4043a15f 应用独立补丁，和父任务的 uevent/DTB 生命周期修复统一集成；补丁只涉及 drivers/mmc/host/{sdhci-sprd-r11p1-ro.c,sdhci.c,sdhci.h}。现有 core/mmc.c 容量诊断保持基线版本。无需改 DT opt-in。data-fix/prepare.py 是初始生成辅助，最终修改及补丁以 data-fix/new 和 check.py 重建结果为准。

下次经授权启动后的验收应同时检查：DMA ready、desc=8、ctrl2 bit12=1/bit13=0/bit10=0、EXT_CSD DMA used=1、ctrl DMA mask=0x10、trns DMA bit=1、cmd/dataerr=0；EXT_CSD REV/SEC_COUNT 和扇区容量合理；GPT 只读读取/分区发现正确。仅有 DATA_END/bytes=512 仍不算验收。若 mask/table 不可用，应在枚举前明确失败；若映射失败，应 EIO/零 bytes 且不启动数据命令。任何后续替换 SDMA64/ADMA64 都必须同步修改地址宽度和描述符布局，不能只开某个 capability bit。

本次未提交、推送、全 Image 编译、刷机、重启或写任何分区。

## 此次集成

此文前面的未提交状态描述准备阶段。此次将 DTB 持久段和 ADMA32 只读修复统一白名单集成到权威 4043a15f；不变更 SELinux 宽容策略。Actions 使用 recovery、benchmark=false，保留 ccache。真实构建结果另记录于 DTB-LIFETIME-BUILD.md，实机验收尚未执行。
