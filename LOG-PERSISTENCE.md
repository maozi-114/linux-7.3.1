# 日志持久化：内核配置与返回宿主归档

基线为 GitAPI 实查的 android-work HEAD a61a152832c16a3ae3953635a71e11bbf4c983fe。只提交日志相关 DT、诊断配置、loader header、verify 与本文；保留该 HEAD 的 DTB 持久段、ADMA2-32、SELinux、PMIC 等改动。不刷入、不重启。完整编译只在 GitHub Actions，单次 workflow_dispatch profile=recovery、benchmark=false。

## 内核最小改动

诊断 DT 的 /reserved-memory/pstore@9efc0000 新增 max-reason=<4>。实读 include/linux/kmsg_dump.h：UNDEF=0、PANIC=1、OOPS=2、EMERG=3、SHUTDOWN=4。kernel/reboot.c 的 emergency_restart 已调用 EMERG，kernel_restart/halt/power_off 已调用 SHUTDOWN，无需再次 hook。fs/pstore/ram.c 从 DT 读取 max-reason，platform.c 将其传给 kmsg dumper，printk.c 按 reason > max_reason 过滤，因此显式 4 可接受真实软件关闭和紧急重启，不依赖 always_kmsg_dump，不伪装 Panic，不添加定时 snapshot。

真实 loader 合成 diag 及三个 CONFIG_CMDLINE 片段去掉 initcall_debug，保留 earlycon、console、loglevel=8、ignore_loglevel 和必要 probe 诊断。保留用户已授权的 panic=5 与 CONFIG_PANIC_TIMEOUT=5：真实 panic 后按原策略延迟 5 秒重启；本次不主动触发 panic 或 reboot。看门狗现有行为不变，这不保证故障下设备永不复位。loader 原有 bootargs 仍原样继承；若外部 loader 自行传入 initcall_debug，仍可能启用，本文不宣称过滤任意外来参数。

关闭 CONFIG_ARM64_RECOVERY_EARLY_TRACE：原实现直接写 pmsg 原始 RAM，不能与标准 pstore 共存。本次不新增原始 RAM 写入。增加可配置 CONFIG_LOCALVERSION="-logpersist-v1"，关闭 LOCALVERSION_AUTO，以 Linux version 横幅识别版本；现有 start_kernel 的 linux_banner、现有 Run /init as init process 是正常阶段记录。loader header 仅增加一条 pr_notice：logpersist-v1: stage=loader-fdt-ready; standard ramoops, no raw trace。该条在 console 初始化前进入 printk buffer，后续 CON_PRINTBUFFER 可回放；不保证死于 ramoops 注册前时仍可跨复位保存。完整源码 SHA 仍由产物 source-commit.txt 绑定，版本标记不冒充 SHA 或 boot_id。

## 新旧 reader 与缓存语义实读

新源码取自上述 GitAPI HEAD；旧源码只读采自设备 /data/local/tmp/ksrc/android_uws6152_4.14.98-test/fs/pstore/{ram.c,ram_core.c,platform.c}，本地证据位于 log-persistence/{base,old}。

新 ram.c 写入 ====seconds.microseconds-D\n（或 C）record 头；旧 ram.c 的 ramoops_read_kmsg_hdr 使用 %lu.%lu-%c 读取，当前非负时间戳在 aarch64 上兼容新 %lld 输出。reason 没有编码于此 record 头，旧 reader 不按 reason 拒绝；新 platform.c 的载荷首行包含真实 Shutdown/Emergency 原因，读取时应检查正文，不能依据 dmesg-ramoops 文件名推断 Panic。诊断配置关闭压缩，采用 D 记录，避免压缩算法跨版本问题。两版 persistent_ram_buffer 均为 DBGC 0x43474244、32 位 start/size 及后续数据；dmesg 使用原有签名与分配顺序。

地址 0x9efc0000、总长 0x40000、record/console/pmsg 各 0x8000 完全不变；ftrace-size、ECC、mem-type 均不新增，ECC 仍默认关闭。dmesg 区 0x30000 分为六个 0x8000 slot，console 起于 0x9eff0000，pmsg 起于 0x9eff8000。有限 slot 会轮转覆盖，接受 Shutdown 也会消耗 slot，不能保证保留无限历史；新 ram.c 只接受一次 dump 的 part=1，超过单 record 内容可能被截断。

两版 ram_core.c 在 mem_type=0 时对普通有效 RAM 用 pgprot_writecombine 的 vmap，对非普通 RAM 用 ioremap_wc；本次保留 0。新版本的 mem_type=2 可用 cached 映射，而旧版将所有非零值视为 noncached，因此尤其不改为 2。write-combined 映射不是磁盘持久性协议，也不等同完整缓存刷写保证；标准 persistent_ram_write 没有提供可承诺任意断电/长按复位保留的持久化事务。本次不引入未经依据的 cache flush 或私有 RAM 布局。软件 dump 需要执行到 dump 点且 ramoops 已注册；硬死机、硬复位、掉电、固件清 RAM、内存重新初始化都可能无日志。console 是有界环形缓冲，早期文本也可能被后续输出覆盖。

## vendor CAPTURE-V2 已实际部署结果（本次不再修改 vendor）

依据 CAPTURE-V2.md：已部署 /vendor/etc/rec_return_capture.sh 与 /vendor/etc/init/rec_return_capture.rc；boot_id 为 1f82a281-a881-44b7-9872-2e5d1802537d。现有 7 次历史成对归档已保全，existing-cache-archives.tgz 长度 1374973，SHA-256 31bd26ece565feb8a2fec128e3d5b1d68bf4393315ab1cb8b1b6fb9e22cc9be0。

部署备份 /data/local/tmp/uws6152-kernel-test/capture-v2-1798562846，保存两个 original、untouched.sha256、p11 原哈希及 pstore-before。已部署脚本 SHA-256 8db33788ecfd5d3c9a985a86bf40fe004e1664121fdcf20b118984d5dacc71e5，rc SHA-256 13f2108581276e5578f41e1013596b8e5df478eb93a9d6b15ca201330b5b07e9；root:root、0644、vendor_configs_file 标签，vendor 恢复 ext4 ro。SELinux 仍是原 Permissive，未改策略；uboot_capture.rc、DSU 脚本哈希保持。

v2 使用 property service 的 boot_id claim 与独占 mkdir 防每启动重复覆盖，先二进制复制 pstore、dmesg、读取者身份，再读取 p11；对全部不可变载荷用相对 SHA-256 清单验证并 sync。只有完整采集、p11 身份容量与实时内容一致才允许已有授权的 p11 清理。p11 无效仍保存 pstore，不清理。archive-test 明确只读 p11，不清理，不伪装自动入口。

本地与设备 sh -n、shell 服务域 snapshot-test/archive-test 通过；真实 archive-test 路径 /cache/rec-return-test-1f82a281-a881-44b7-9872-2e5d1802537d-20261229T164728Z-u1167.88-4636，状态 payload-verified-and-sync-ok、archive-test-no-erase。当时 pstore 为空，不能宣称获得新内核日志。同 boot_id 两次 auto 拒绝重复，属性恢复旧值，p11 前后哈希一致。三项隔离集成测试及属性丢失重入不覆盖通过。没有重启验证下一次真实 init/post-fs 两次入口；cache 不可用时只有易失 /dev 副本，不能保证新内核 eMMC 故障时落盘。sync 不能保证故障硬件断电耐久。回滚仅恢复备份两个 original、权限/标签、sync/remount ro，不覆盖其他 vendor 文件。

## 验证与产物要求

verify-recovery 保留所有原 DTB 持久段、ADMA、SELinux、驱动检查；新增 max-reason 与原布局检查、LOCALVERSION、panic=5、无 initcall_debug 配置、无 early trace 符号与 magic，以及正常 console marker 存在的检查。构建后需核验 source-commit、SHA256SUMS、Image-validation.json、实际 config 和 DTB；构建成功不表示实机启动成功或已捕获 software shutdown。提交/run/artifact 的最终取证写在本地构建结果附录，避免为记录自身 SHA 再提交与再次构建。

## panic5 参数恢复

修正此前超出日志保存范围的 panic0 改动：仅恢复 loader diag、三个 CONFIG_CMDLINE、两处 CONFIG_PANIC_TIMEOUT 与 verify 为原有 panic5。真实 panic 后延迟 5 秒重启策略保持用户原设定；没有主动触发 panic、重启、刷入或修改 vendor。max-reason=4、去除合成 initcall_debug、关闭 raw trace、版本标记及归档结果保持。此次构建在修正后的源码提交上单次 dispatch recovery。
