# SharkL5 AP watchdog recovery integration

权威基线：android-work 9c4e7fb3c51dcd77a2343bc52a46371c47f9d1c8，base_tree 179c316e7f52e66d05406ae658477fd811e3d9b5。通过 Git Data API 读取权威文件并作精确修改；不使用旧 linux HEAD 覆盖远端。只提交 watchdog 驱动/binding、独立 watchdog dtsi、主 recovery DTS include、ci/configs/recovery-integration.config、ci/verify-recovery.py 与本说明。现有入口、PMIC、clock、mmc 文件全部由远端 base_tree 保留；不提交 eMMC 代理工作树。

审查后舍弃候选的无界 high-low-high counter 循环、通用 set_timeout/set_pretimeout 改写、通用 suspend/cleanup 改写。原 counter 读取和 timeout/pretimeout 函数逐字保留；原装载前 busy 轮询有次数上限。SharkL5 增加装载后 readl_poll_timeout，10us 间隔、1000us 上限。所有新增轮询有界。

通过 sprd,sharkl5-wdt compatible 识别专用路径。SharkL5 enable 只开启时钟，不改 CTRL；probe 读取并打印原始 CTRL/CNT_EN/NEW_VER。CNT_EN=0 时既不 start、不 ping，也不修改 NEW_VER。CNT_EN=1 且 NEW_VER=1 时同步 reload，确认 busy 清除后设置 WDOG_HW_RUNNING，注册给 core 持续喂狗。运行中的 legacy 模式拒绝转换并报告错误。只有用户显式 start 才为停止的 SharkL5 设置 NEW_VER。共享 ping 只重新装载计数，避免 core 心跳调用 start 修改固件 INT/RST 策略；这是保留的必要共享变更。

SharkL5 的失败清理发现计数器仍在运行时保留时钟引用；RTC enable 失败也尽可能保留运行中 AP gate。此为避免失败路径静默停狗的有限专用保护，不提供失败后 feeder，可能累计时钟引用。仅 SharkL5 运行时 suspend 返回 -EBUSY，防止尚未被用户打开的继承 watchdog 被旧路径停掉。SP9860 的 enable/cleanup/suspend 保持原路径。未实现深睡喂狗。

真实 live DT 节点：/soc/watchdog@322f0000，reg 0x322f0000/0x10000，GIC SPI79 level-high，pmic_aon_gate 时钟 ID55/65，timeout-sec=12。独立 dtsi 在 PMIC dtsi 后 include。数值 cell 带常量名称说明，以适配现有直接 dtc 的 CI，不修改 build.sh。真实 provider 为 /soc/aonapb-gate，compatible=sprd,sharkl5-aon-gate。未创建 fixed-clock 替代。

recovery 要求 WATCHDOG、WATCHDOG_CORE、SPRD_WATCHDOG、WATCHDOG_HANDLE_BOOT_ENABLED、WATCHDOG_SYSFS 内建，WATCHDOG_OPEN_TIMEOUT=0；NOWAYOUT 保持既有配置。CI 验收最终 config 并通过 fdtget 检查实际编译 DTB 的 compatible、地址、IRQ、timeout、status、clock-names、两路时钟和实际 gate phandle，不以源码文本替代产物验证。原有 Image、入口和 PMIC 验收全部保留。

离线验证：收窄后的 sprd_wdt.c 单独编译为 ARM64 relocatable 对象，零 diagnostics；独立 recovery DTS 编译成功，实际节点全部断言通过。仅原有 memory/warm-boot/apapb-gate/aonapb-gate 四项 dtc 警告。Python 验收脚本编译及精确差异空白检查通过。未运行本地全内核编译，未声称 dt-schema 已通过。

远端将以 Git Data base_tree 白名单提交、非 force 更新引用，提交前后核对 HEAD，并且只 dispatch 一次 profile=recovery、benchmark=false。构建结果将在本地说明补充，提交对象内的本说明记录提交前已完成的事实。

本次不假定 watchdog 是数秒关机根因，不证明 bootloader 已启动它；接管只能在驱动 probe 之前计数器尚未到期时发生。运行中的 legacy、clock/IRQ/probe/注册失败仍可能超时。bootloader cmdline 可覆盖 core handle_boot_enabled/open_timeout，需现场日志确认。编译成功不等于启动验证。不打开 /dev/watchdog、不刷机、不重启、不写 misc 或任何裸分区。凭据只在进程内读取使用，不输出、不提交。
