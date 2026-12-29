# UWS6152 recovery 7.3.1 PMIC reset fix

本轮以用户观察“进入 recovery 数秒后直接关机，随后返回 Android”为事实；没有证据证明这次关机是 panic。改动仅修正 SharkL5 已请求 restart 后的处理顺序，不宣称修复失电或 bootloader watchdog，不执行刷机或重启。

## 复位链路与最小修复

真实旧 4.14 `evidence/old-spi-adi.c` 给 SharkL5 注册 priority=128 的 ADI restart notifier；旧 PSCI 文件不注册 restart。SC2730 通过 ADI 配置 watchdog，是该 BSP 已有的复位实现。

目标 `kernel/reboot.c:devm_register_restart_handler()` 调用 `devm_register_sys_off_handler(... SYS_OFF_MODE_RESTART, SYS_OFF_PRIO_DEFAULT, ...)`；`include/linux/reboot.h` 定义 DEFAULT=0、HIGH=192。这里没有将默认值转换为128。此前 PMIC-RESTART.md 中“目标 ADI 默认128”的说法错误，现明确更正。目标 PSCI notifier priority=129，因此当前默认 ADI 位于 PSCI之后；固件调用不返回就无法到达 ADI。

本次仅在 `drivers/spi/spi-sprd-adi.c` 的 SharkL5 专用回调注册处使用 `devm_register_sys_off_handler(dev, SYS_OFF_MODE_RESTART, SYS_OFF_PRIO_HIGH, callback, sadi)`。通过已有专用回调函数身份判断，不扩大到其他兼容型号。192大于129，先使用旧BSP复位路径；失败或1秒仍未复位返回NOTIFY_DONE，保留PSCI后继路径。非SharkL5仍使用原 devm_register_restart_handler，公共PSCI不变。非默认优先级注册要求唯一，若192已被占用会明确报错，不静默降级。

没有改变寄存器写序列或probe阶段增加PMIC写操作。SC2730地址继续为 rst_status=0x1bac、module_en=0x1808、clk_en=0x1810、watchdog_base=0x40；watchdog low/high/ctrl/lock为+0/+4/+8/+0x20，unlock=0xe551，enable bit2，run bit1、reset bit3。顺序与真实旧ADI一致；已有候选保留现代正确32768Hz换算，50ms=1638 ticks（旧式(50*1000)/32768仅为1）。不额外加NEW bit、锁回写、供电保持或充电寄存器写。ADI读命令现代offset与旧physical地址低17位等价的前提仍待硬件验证，不能因局部编译就宣称实测成功。

## 完整启动日志与关机解释边界

完整读取并json.loads `evidence/boot-20261229-1955/uboot.txt`，解码stdout至 `evidence/pmic-reset-fix/uboot-complete-decoded.txt`，SHA256=3f5a7a8aa0d1c92c463f87c3e3ba3b019684d83fcde7c8b86df78f29b713da65。按完整U-Boot banner划分为6批（physical_batch为文件物理顺序，未证明环形分区时间顺序）：

| 批次 | POR_OFF_FLAG | raw rst_mode | watchdog int raw | 其它 |
| --- | --- | --- | --- | --- |
| 1 | 0x20 | 0 | 0x0 | merge_dtbo，undefined |
| 2 | 0x0 | 40 | 0x8 | normal，not in calibration mode |
| 3 | 0x20 | 0 | 0x0 | merge_dtbo，undefined |
| 4 | 0x0 | 40 | 0x8 | normal，not in calibration mode |
| 5 | 0x200 | 0 | 0x0 | is_7s_reset=0x1000，normal，merge_dtbo |
| 6 | 0x0 | 40 | 0x8 | normal，not in calibration mode |

这些是交替启动分支，不能用最后一批normal排除此前recovery尝试。merge_dtbo本身也不是进入新内核的证明；保存日志没有新内核入口实证。POR_OFF的bit语义缺少已核实定义，不能把0x20或0x200擅自解释成特定断电源。raw40/0x8可与旧正常watchdog重启一致，但无法证明前一批失败是panic，且不同启动批次不可混用归因。

另完整base64解码已保存的 `evidence/boot-20261229-tw/uboot-log.json`，保留4MiB分区副本 `uboot-preserved-partition.bin`，SHA256=3425639d93316f2e32022305aa6156e5a39090e45b9cfb299c8d1aa3782015d1。本轮未写该分区。

旧ADI的复位watchdog只在restart callback启动，probe本身不会开始该50ms复位。AP watchdog是另一个设备，旧sprd_wdt probe使能接口并注册watchdog，不能据此得出bootloader是否留下运行中的计数器。新最小recovery未完成AP watchdog接管；若固件遗留watchdog，数秒后到期是一种待证实解释，当前没有运行寄存器/固件代码证据，未盲目停狗或添加喂狗。

只读取得真实旧 `drivers/power/supply/eta6947-charger.c`。feed work正常重调度为HZ*15；ETA6947_FEED_WATCHDOG_VALID_MS=50是首次工作调度延迟，不能当作硬件超时时间。现有证据不足以把充电watchdog与几秒关机关联。没有通过伪SC2731 compatible启用poweroff；供电保持/硬件欠压/固件策略仍未排除。

## pstore证据

本轮读取当前Android dmesg（含-s 4194304）、ramoops模块参数、pstore目录，完整JSON和解码文本在 `evidence/pmic-reset-fix/live-readonly.*`、`ramoops-status.*`。当前pstore为空。dmesg最早记录已经约300秒，未发现本次早期ramoops signature/size/reset/ECC初始化行；扩大读取大小不能恢复已经覆写的ring buffer。不能声称Android清理了pstore，也不能认定ECC失败或签名重置。

模块参数可见console_size=32768、dump_oops=1、ecc=0、ftrace_size=0、mem_address=2667315200（0x9efd0000）、mem_size=262144、mem_type=0、pmsg_size=32768、record_size=32768。该参数快照不是启动时每个zone头信息。旧ram_core会校验signature及size/start并在无效时重置，但本次缺失对应运行日志，无法证明实际走了该分支。未读取或修改/dev/mem，未清除pstore。

入口EARLY_TRACE保持现有实现，不扩大console写入。pmsg仅全零才写的门槛可能使marker跳过，但本轮没有读取到该物理区域头，不能把“可能”写成已发生。

## 验证与部署边界

build-src与linux两树同步同一注册改动。使用现有Kbuild compiler flags运行 `python3 pmic-compile.py`，仅编译ADI和hwspinlock对象到out-pmic，两者返回0；`git -C linux diff --check`通过。未在本地编译完整内核；对象通过不等同完整链接或实机复位验证。

远端提交脚本严格要求android-work HEAD=e9f1550655aa6033741160ae563ed5172cea6bfb，先取得远端ADI原文并断言只包含本次注册段差异，再以GitData base_tree保留所有远端入口/DTB/EARLY_TRACE改动，更新ref使用force=false并复核。提交只包含驱动和本报告；使用[remote-recovery]避免push构建，显式dispatch一次profile=recovery。提交与runURL保存在pmic-reset-result.json。

本轮不写uboot_bak/uboot/misc/dtb，不触发panic、重启或刷机。下一步需远端成功产物后由父代理按已有一键脚本处理，再以实际recovery存活/电源行为和早期持久日志判断根因。
