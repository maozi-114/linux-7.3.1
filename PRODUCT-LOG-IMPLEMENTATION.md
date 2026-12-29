# 独立 product/p38 持久日志候选实现

完成范围：已准备实际独立内核补丁、静态 early 日志服务、根 ramdisk rc/手动校验脚本、可逆派生 ramdisk，以及本地小对象和配置检查。全部位于 `product-log/`；未提交远端，未刷入、重启、格式化或向裸 p38/recovery 写入，未调用完整 Image 编译。没有对当前 4.14 执行写测试。

## 权威基线与内核改动

通过只读 GitHub API 核对 `android-work` HEAD 为 `7015f4265c03e44196efd41975a092fa012efcc4`，获取该提交 host/core/mmc_ops/config/build/DT 及匹配 SDHCI 头文件。凭据只在进程内存使用，未输出或保存到交付文件。

独立补丁：`product-log/emmc-normal-rw.patch`。原样基线在 `product-log/base/`，候选在 `product-log/new/`。该补丁直接针对远端 HEAD，不叠加本地旧副本。

- 用显式 DT `sprd,legacy-mmc-rw` 替换板级 `sprd,diagnostic-pio-read-only`，probe 要求两者恰有一个且必须 `sprd,preserve-boot-power`。旧 DT 仍走原 RO；新 DT 走正常 MMC 路径。
- 正常模式不再通过诊断白名单拒绝 CMD6、CMD24/25、可靠写 CMD23、cache flush 和 MMC core 请求；交回标准 MMC/SDHCI 层处理参数、超时、R1 状态、DMA 映射及错误。没有增加新的“保护模式”核心框架。
- 正常模式 host get_ro 返回 0，取消人为诊断 RO；没有调用 blockdev setrw，也没有绕过卡返回的写保护/命令错误。原 core 的 `mmc_r11p1_diagnostic()` 仅匹配旧 DT，因此新 DT 不执行 `mmc_card_set_readonly()`，并自然恢复现存标准初始化分支：ERASE_GRP_DEF、需要时 PART_CONFIG 切回 user area、POWER_OFF_NOTIFICATION、HPI、CACHE_CTRL 和后续标准状态设置。正常 EXT_CSD 初始化是 MMC 规范配置，不应描述为擦除用户数据。
- core 唯一代码变更为保留新 RW 模式下的 EXT_CSD decode/SEC_COUNT 元数据日志；未重写 MMC 初始化，不改 mmc_ops.c。
- 保持 ADMA2-32、8-byte descriptors、V4、32-bit DMA aperture 和现有 no-PIO 策略、一位总线、最高 25MHz、无 HS/DDR/HS200/HS400/CQE；保留 boot partition 不导出、PM 关闭和 boot 电源/引脚状态。未更改 PMIC、供电或高速时序。
- 在实际合并的 `ci/configs/recovery-init.config` 启用内建 EXT4_FS/JBD2/CRC16/FS_IOMAP。现有 init 配置的 permissive 设置未改变；未新增 SELinux 规则。

## 实际 early 日志入口与挂载身份

`product-log/init.rec-logs.rc` 作为根 `/init.rc` 首行 import，无条件加载，`on early-init` 显式启动 `/sbin/rec-logd`，不等待 vendor、system 或 /tmp。程序为 aarch64 静态 ELF；源码 `product-log/rec-logd.c`，本地编译命令：

```sh
gcc -static -Os -Wall -Wextra -Werror -o product-log/rec-logd product-log/rec-logd.c
```

程序先写 `/dev/rec-log-ram`，保存非清空式 klogctl 初始 dmesg 和 `/proc/version`，从 `/dev/kmsg` 最旧保留记录持续读取；不是读取会消费全局日志的 `/proc/kmsg`。每批最多读取 256 条以免刷屏阻塞同步；环形日志覆盖会记录 overrun。没有 kmsg 时改为每 5 秒保存非清空式 ring 快照，完整性弱于 kmsg。

每 2 秒尝试身份检查，最多 30 次。只有下列检查全部成立才 RW mount：

| 项目 | 期望 |
| --- | --- |
| uname release | 7.3 开头；旧 4.14 明确拒绝 |
| CID | 13014e53304a394e3810168b749dc600 |
| mmcblk0 总扇区 | 122142720，单位 512B |
| p38 partition / PARTNAME | 38 / product |
| p38 起始 / 长度 | 9793536 / 204800，单位 512B |
| 块节点身份 | /dev/block/mmcblk0p38 必须是 block，设备号与 sysfs 相同 |
| 挂载互斥 | mountinfo 不得存在该设备号的任何挂载，包含 by-name alias |
| ext4 superblock | offset 1024 读取完整；magic 0xEF53 |
| ext4 UUID | 5b07c675-9784-5ea4-b88b-5c7cff9b142c |
| ext4 LABEL | product |
| RO 属性 | 整盘与 p38 均为 0，不使用 setrw |

核对 ext4 身份发生在 mount 前，因为正常 RW ext4 mount 可能回放 journal。检查失败、容量 0、节点不存在、身份不符或已挂载，都会在 `/dev/rec-log-ram/status.txt` 明确给出原因并只留 RAM；不尝试其他分区、不跟随 `/product`。

挂载点独立为 `/rec-logs`，拒绝 symlink，参数 `nosuid,nodev,noexec,noatime,errors=remount-ro,commit=5`，不使用 discard、不格式化、不清空。挂载后再次核对 st_dev。每次启动在 `boot-<boot_id>` 新建私有目录，已有同名目录会拒绝复用。保留原 build.prop 和 lost+found。

每启动目录保存 `kernel-version.txt`、`initial-dmesg.txt`、`identity-before-mount.txt`、`mounts.txt`、持续 `dmesg.log`、`uptime.txt`、`status.txt` 和 `/tmp/recovery.log` 快照。dmesg 达 2MiB 轮换一份 `.1`，初始 dmesg 单独保留最多 8MiB；recovery.log 保存末尾最多 2MiB。每 5 秒刷新快照并 `syncfs`，不每行 sync。低于 16MiB 空间不进入持久采集，低于 8MiB、追加失败、syncfs 失败或文件系统只读时回退 RAM，不自动删除既有启动目录或原文件。日志可能含敏感信息，目录/文件权限 0700/0600。

## recovery fstab 协调与可逆派生

原 `etc/recovery.fstab` 的独立 product 行在派生 ramdisk 中注释保留，避免 TWRP 同时拥有 p38 并生成 product_image 项；不新增 TWRP /rec-logs 条目，挂载由 rec-logd 单独负责。根 `/product -> /system/product` 不改。即使仍有别名挂载，运行时还按设备号拒绝双重挂载。

`product-log/derive-ramdisk.py` 先备份原 cpio 与原 lz4，再离线处理 newc 条目，保留全部未修改条目的 payload/元数据。仅改 `init.rc`、`etc/recovery.fstab`，新增 `init.rec-logs.rc`、`sbin/rec-logd`、`sbin/rec-log-check.sh`。3531 原条目中 3529 个逐项一致，候选共 3534 条目。文本修改见 `product-log/ramdisk-product-logs.patch`，新增文件见 `product-log/ramdisk-overlay/`。

原件可从 `product-log/backup/` 恢复派生输入，原工作区原件未覆盖。派生文件为待审候选，未拼装/刷写 recovery 镜像，也未确认包含新内核和候选 ramdisk 后的最终 recovery 分区空间与 Android boot header。

## 新内核首次小文件校验方法（尚未实机执行）

下次由父任务审查并授权部署后，在同一次新 7.3 启动核对：完整 ADMA ready/CMD8 DMA used=1/desc=8、有效 EXT_CSD REV/SEC_COUNT、容量、GPT、p38 身份以及 kernel-version。只看到 bytes=512 或旧内核备份成功均不足。

只读身份检查：

```sh
/sbin/rec-log-check.sh --identity
cat /dev/rec-log-ram/status.txt
```

review 初始日志后，手动小文件测试：

```sh
/sbin/rec-log-check.sh --write-verify
```

此脚本不被 init 或守护进程自动调用。它只接受 7.3，重新检查 CID/容量/p38/ext4，要求 `/rec-logs` 已挂载到同一设备且 RW。在该文件系统创建唯一 `.rw-check-<pid>.bin` 普通文件，大小 4096B、文件偏移 0、缓冲区对齐 4096B；O_EXCL/O_NOFOLLOW/O_SYNC 写固定图样，fsync，重新以 O_DIRECT 读取 4096B 并逐字节比较，再 fsync 目录和 syncfs。保留文件和 PASS/FAIL 输出供审查；失败不退回缓存读而冒报成功。它不是裸扇区写测试，ext4 会自行分配数据与元数据位置。没有任何当前 4.14 写测试结果；本地仅执行拒写分支。

## 已完成本地检查与尚未证明的限制

- `python3 product-log/check.py`：host 和 mmc.c 两个小对象编译 returncode=0；`git apply --check` 通过。编译匹配本次远端 SDHCI 头文件，避免本地旧头缺少 NO_PIO 常量而假失败；这仍不是完整远端内核链接验证。
- `python3 product-log/config-check.py`：复用既有配置、权威 host Kconfig，merge + olddefconfig 后 EXT4_FS/JBD2/CRC16/FS_IOMAP/MMC/MMC_BLOCK/驱动均为 y。未调用 Image target。
- 静态日志程序 `-Wall -Wextra -Werror` 编译通过；手动 sh 脚本语法通过。
- `python3 product-log/test.py`：20 项离线身份正反例通过，包括容量零、旧内核、CID/边界/设备号/名称错误、假普通文件节点、别名已挂载、ext4 magic/UUID/label 错误；实际宿主 `--check` 和 `--write-verify` 均在写入前 REFUSE。
- newc 条目一致性与 legacy lz4 解码校验通过。未测试真实 Android init parser、SELinux 域、MMC ADMA32 读链、ext4 实机 mount、4KiB 写读或硬复位恢复。
- early 用户态只能保存 init 启动时仍在 ring 中的早期 MMC 消息。若内核启动前已覆盖或服务尚未运行就崩溃，不能追回。
- 5 秒 syncfs 是合理节流，不是硬复位/掉电保证；eMMC cache/FTL/掉电行为、journal 回放和驱动错误仍可能丢最近数据。O_DIRECT 读回通过也不证明断电后的介质持久性。仍需 pstore/串口补足极早期失败证据。

## 备份与最终工件校验

设备原 p38 备份继续保留：`/data/local/tmp/uws6152-kernel-test/product-original.img`，104857600 字节，SHA-256 `1e5d09639b5ceb976302250dd36696bcd9cc5ec2525ba74506f1ec03fe0e0c01`。本轮未读取/改写该设备文件或裸分区。

| 工件 | 字节 | SHA-256 |
| --- | ---: | --- |
| backup/ramdisk.original.cpio | 55149568 | 5ef432c9b50b3ee17d702d6304b2058e4404a6f8bc521f7abd00ca90f21f2f4f |
| backup/ramdisk.cpio.lz4 | 20856557 | a613b00f10147bb5747dfad0d5eed033424af88cae280fa398b6c81ce93b80cb |
| rec-logd | 480920 | 0f42d8fe3d13017cd89620038cc7bf7904166e39099ad73984e5a0fc852a2018 |
| ramdisk.product-logs.cpio | 55631872 | c916850f0db3ad04129c31374dd3e8e35543e34e73dffad1b471d02a17cb89c6 |
| ramdisk.product-logs.cpio.lz4 | 25243644 | 3771f151c27f522bd2a17458c15ae4b1c9a15ea98b58c86a641e9f7e9268d649 |

完整 manifest 为 `product-log/ramdisk-manifest.json`。正常初始化会恢复标准 MMC 命令能力，因此下次启动其他原 recovery 服务的行为仍需父任务整体审查；本候选没有去改 misc/uboot/dtb 分区或执行任何启动操作。

## 最终审查修订（覆盖上文旧候选描述）

采集进程仅写有界 RAM 文件：初始 ring 最多 8MiB，dmesg 两份各最多 2MiB，fallback 16KiB，身份/status/版本/uptime/恢复日志固定大小；整个 RAM 目录约 15MiB 上限。单独且唯一的 fork 工作进程承担身份检查、mount、持久复制、recovery.log 最多 2MiB 采样及 syncfs。15 秒无心跳由采集进程 SIGKILL，不重启工作进程；不可中断的内核 IO 可能留下至多一个待终止进程，但不能累积进程，也不阻塞 kmsg。身份失败至多 30 次、间隔 2 秒；工作进程被阻塞时适用 15 秒超时。持久日志以 5 秒快照复制有界 RAM 环，可能因轮换竞态重复/漏失记录，不能视为无损日志。其他 root 进程仍可在检查与 mount 之间竞争；fstab 移除 product 自动所有权与设备号拒绝检查降低冲突，不构成全系统强制锁。

最终派生使用 XZ、CRC32、LZMA2 8MiB 字典；文件 product-log/ramdisk.product-logs.cpio.xz 为 11774744 字节（约 11.23MiB），SHA256 8a04989d38ec5640030d5d624f0528bc4fbdec6497d375e4d983b1f9bae31fec。解压后 cpio 为 55672320 字节，SHA256 d0bbb306d385f2df7c7c189348de04b4968b31f3a40c0cf0d21f12259ca6c6af，逐字节解压哈希通过。旧 LZ4 文件作废，不能用于替换现有 XZ。newc 仍仅声明五项变化，3529 原条目 payload 与元数据一致，包括 init 与 sepolicy。rec-logd 为静态 ELF64 AArch64，521512 字节，SHA256 9eee2a5e6f636f6b351f12449d98df80ddd58c698c3301ce3160f9b10bca81f6。

根 init.rc 第一行 import 符合 Android init 顶层 import 语法；early-init start 对应 disabled/oneshot service，命令及 class/user/group/seclabel 均为原 Android init 标准语法。尚未运行原 Android init 的 host parser 或实机启动，不能把静态语法审查描述为实机可运行证明。原 init/sepolicy 不改，内核 permissive 参数继续由 CI 强制检查。

CI 保留原 DTB 生命周期、ADMA、SELinux、panic=5、max-reason=4 等验证，将 RO 专属 DT/日志断言对应改为正常 RW 属性及诊断兼容标记，新增 EXT4/JBD2/CRC16/FS_IOMAP 内建和 ext4/JBD2 链接符号检查。提交仅小型源码/配置/工具/说明，原 ramdisk 与派生压缩件留本地。不执行任何写测试、刷机、重启或 vendor/misc 改动；7.3 的 mount 与读写尚未在实机证明。
