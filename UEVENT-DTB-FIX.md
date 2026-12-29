# Recovery uevent / DTB 生命周期修复

基线：`4043a15ff93805ecea0836b1af0de6c324a2a5db`，通过 GitHub API 只读核对 `android-work` HEAD 并逐文件下载。补丁只基于 `uevent-dtb-fix/base/` 中的该版本；未用旧 `build-src` 覆盖远端文件，未提交、推送、触发远端构建、刷机、重启或写分区。**实机未测；未做本地完整内核编译。**

交付：`uevent-dtb-lifetime.patch`、本报告、`uevent-dtb-fix/validate.py` 及 `uevent-dtb-fix/validation/` 证据。patch SHA256：`e7e7784d583270567b9d9d09aae918fa3e9161dabf3b6ebf8511bd80fd53068e`。

## 结论与证据边界

权威源码存在确定的 FDT 生命周期缺陷：内嵌 FDT 放在 `.init.data`，正常 ARM64 路径不复制 FDT 内容，live OF property 的名称、值以及 alias 名称直接指向原始 FDT。`free_initmem()` 显式把覆盖该 FDT 的页面毒化并释放，早先的 `memblock_reserve()` 不能阻止这一步。应将整个可修改 FDT blob 和原有 8192 字节扩展空间移到持久的可写、可加载段中。

这一缺陷与实机 Oops 的时间、指针类型和读取路径一致，构成应修复的明确 use-after-free。现场更支持 **OF_ALIAS 字符串**，不是 `OF_COMPATIBLE_N` 的整数参数。但不能把以下静态证据写成“已在实机证明并修复”：本地 `next-init-emmc/artifact/` 声明来源为 4043a15f 的 Image 与现场个别代码/格式地址存在差异，尚未取得崩溃时原始执行内核的完整内存/精确符号。补丁修复确定缺陷，最终对该次 Oops 的闭环仍需下一次实机启动。

## 日志与现场

证据文件：`evidence/boot-4043a15f/console-ramoops-0`、`dmesg-ramoops-0`。

- `4.233392`：`Freeing initrd memory: 10436K`。
- `4.271274`：`Freeing unused kernel memory: 896K`，不是假设中的约 4.02 秒。
- `5.727098`：原 `/sepolicy` 成功加载；permissive 已生效。
- `8.250026`：ueventd（PID 66）在 `string_nocheck+0x1c/0x68` Oops，读取 `ffffffffff600000`。
- 调用链：`of_device_uevent+0x144/0x174 -> add_uevent_var -> vsnprintf -> string_nocheck`，由 sysfs `uevent_store` 写入触发。
- `8.265541`：init 报 ueventd 收到 signal 11。
- `69.598959`：等待 `/dev/.coldboot_done` 60000ms 超时。

`x7 = 5f5341494c415f46` 的小端字节为 `F_ALIAS_`；`x13 = 3d4e5f454c424954` 是 `TIBLE_N=`。后者可为前一个格式化步骤留下的寄存器内容，不能单凭它判定故障字段。`OF_COMPATIBLE_N=%d` 本身不读 `%s`。

权威 `drivers/of/device.c:233-247` 顺序是 compatible 列表、`OF_COMPATIBLE_N=%d`、alias 列表；alias 分支使用 `add_uevent_var(env, "OF_ALIAS_%d=%s", seen, app->alias)`。`drivers/of/base.c:1999` 的 `ap->alias = start`，而 `start` 来自 `/aliases` 属性名 `pp->name`，并未复制。

4K 页配置下 `FIXADDR_TOP = -8MiB`、`FIX_FDT = 514`，FIX_FDT 基址为 `ffffffffff5fe000`。`x20 = ffffffffff5ff8d9` 是窗口基址加 `0x18d9`；`x9 = 0x727`，二者相加恰为故障地址 `ffffffffff600000`。即 `%s` 已连续读 1831 字节仍未遇到 NUL，跨过两页 FDT 映射末端。它不是一个单纯的低地址错误指针；是位于 FDT 窗口内的字符串指针失去有效终止内容。

已对本地来源声明为 4043a15f 的 Image 反汇编：`of_device_uevent` 位于 `ffff8000802a0010`，大小 `0x174`；`+0x140` 从 alias_prop 取 alias 指针，`+0x150` 调 `add_uevent_var`，格式常量为 `OF_ALIAS_%d=%s`；`string_nocheck+0x1c` 指令为 `3869684b`，与 Oops code 完全一致。但该产物 alias 调用返回偏移是 `+0x154`，日志是 `+0x144`；产物格式常量也不等于现场 `x26` 对应地址。因此反汇编用于确认路径和指令语义，不宣称该产物与实机执行 Image 已逐字节同一。

## 源码与符号因果链

1. `arch/arm64/kernel/recovery-dtb.S` 原来指定 `.section .init.recovery.dtb, "a"`。
2. `vmlinux.lds.S:278-284` 在 `.init.data` 内 KEEP 该 section。
3. `setup_machine_fdt()` 先由 `recovery_prepare_fdt()` 将 loader 的 bootargs/initrd 边界复制合并到内嵌 FDT，再令 `dt_phys = __pa_symbol(__recovery_dtb_start)`；普通 FIX_FDT 路径映射它并做 early scan。
4. `drivers/of/fdt.c:1206-1219` 的 `early_init_dt_verify()` 只校验头部、保存 `initial_boot_params` 和物理地址、计算 CRC，没有复制 FDT。
5. ARM64 `setup_arch()` 使用 `unflatten_device_tree()`。`early_init_dt_alloc_memory_arch()` 的 memblock 分配仅供新 node/property 结构和 OF 辅助数据；不意味着复制原 FDT 属性内容。
6. `populate_properties():151-153` 明确执行 `pp->name = (char *)pname; pp->value = (__be32 *)val;`，两个指针仍在 FDT 中。缺失的 `name` 属性有单独合成复制，但不改变普通属性的所有权。
7. `of_fdt_unflatten_tree()` 同样调用 `__unflatten_device_tree()`，只把结构分配器换成 kzalloc，不自动深复制属性。它并不能补救本次 ARM64 early-boot 路径。
8. `unflatten_and_copy_device_tree()` 是存在的复制接口，但当前 ARM64 路径没调用；该版本该接口也只更新 `initial_boot_params`，不更新 `initial_boot_params_pa`，不能在不了解下游物理地址使用的情况下随意替换。本补丁选择永久段，无需改这两个指针。
9. `arch/arm64/mm/init.c:389-404` 在 `free_initmem()` 对 `lm_alias(__init_begin)` 至 `lm_alias(__init_end)` 调用 `free_reserved_area(..., POISON_FREE_INITMEM, ...)`，然后撤销 kernel-image 的 init 虚拟映射。FDT fixmap 是另一组 PTE，不会因此自动变成有效的永久数据；它仍可读到被释放页的内容，直到字符串越界。

4043a15f 产物 `vmlinux.nm` 中：

| 符号 | 地址 |
| --- | --- |
| `__init_begin` | `ffff8000804e0000` |
| `__recovery_dtb_start` | `ffff800080538000` |
| `__recovery_dtb_end` | `ffff80008053b800` |
| `__init_end` | `ffff8000805c0000` |

DTB 与备用空间共 `0x3800` 字节，全部落在会被释放的 init 区间；该区间长度 `0xe0000`，正好对应日志的 896K。即使不依赖现场格式推断，该符号关系已足以确认生命周期缺陷。

## 最小修复

补丁改三个文件：

- `recovery-dtb.S`：改为 `.recovery.dtb, "aw"`，保留原 blob、8 字节对齐及 8192 字节扩展空间。
- `vmlinux.lds.S`：从 `.init.data` 移除，改在 `RW_DATA(...)` 之后显式输出 `.recovery.dtb`；位于 `__init_end` 之后、`_edata` 之前。增加 `__recovery_dtb_start >= __init_end` 链接断言；现有空、对齐、2MiB、加载范围断言全部保留。
- `ci/verify-recovery.py`：为最终 Image 的符号表增加同一生命周期检查，使旧 4043a15f 产物不能误通过验证。

保留 DTB 的整个内核生命周期是刻意的所有权选择，并非泄漏一个每次启动重新分配的副本。当前 payload 加备用空间固定 14KiB，原先也已在 Image 中；不追加 Image 外 DTB。`.recovery.dtb` 有 A/W 标志，以满足 early `/chosen` 原地改写；后续 FDT FIX_FDT 仍按原路径映射为只读。

不改通用 OF 输出、不跳过 sysfs uevent、不截断 alias、不抑制 Oops、不删除 compatible、不更改 SELinux，也不改 eMMC 驱动。

## initrd 与动态属性

loader FDT 的 bootargs 和 initrd 两个边界原本就通过 `memcpy` 保存，在清空 loader FIX_FDT 前已脱离 loader 指针。补丁不改变这条路径，也不把内嵌 FDT 放进 initrd。正常内核镜像范围保留覆盖新持久段；只移动 init 范围外的 blob，不另加 memblock 复制、释放或二次 reservation。

initrd 值被 early DT 扫描读取成 `phys_initrd_start/phys_initrd_size`，其释放是独立过程。日志先释放 initrd、再释放 init 内存；不能把两者混为一个事件。未发现证明 initrd 与 kernel DTB 重叠的证据，不能凭本次 Oops 宣称 initrd overlap。

静态 boot-tree property 不会因 `of_node_put()` 自动深复制或获得所有权。动态 OF 的 `__of_prop_dup()` 会 `kstrdup` 名字、`kmemdup` 值，且单独标记 OF_DYNAMIC；这与 unflatten 保留原 blob 指针是两条路径。该产物 OF_OVERLAY 未启用，没有理由把本次归因于 overlay 重复释放。

## 验证

执行：`python3 uevent-dtb-fix/validate.py`，全部通过。脚本只操作本地测试文件，没有完整内核构建或设备操作。

1. 独立 patch 对下载的 4043a15f 文件执行 `git apply --check` 成功，验证器 Python 语法通过。
2. 用 clang 实际汇编候选 `recovery-dtb.S`，嵌入该版本产物 DTB；`llvm-readelf -SW` 显示 `.recovery.dtb` 为 PROGBITS、WA、大小 `0x3800`、对齐 8，无 `.init.recovery.dtb`。
3. 候选完整 `vmlinux.lds.S` 利用已有本地生成头成功预处理，并检查 `__init_end < DTB clause < _edata` 的文本顺序。这里使用的是已有本地头，不能等同于完整权威版本构建。
4. 抽出候选真实输出段和全部 DTB ASSERT，用 ld.lld 链接上述小对象成功：`__init_end = __recovery_dtb_start = 0x20000`、`__recovery_dtb_end = _edata = 0x23800`。
5. 负向测试故意使 DTB 落入 init 区间，链接器以 `Recovery DTB overlaps freed init memory` 拒绝；4043a15f 旧产物也明确不满足新增生命周期检查。
6. 边界检查原始 DTB 的所有 property 名及 28 个 compatible 属性共 33 个字符串：均在结构/strings 区间内，均有结尾 NUL，没有空元素。DTS 的 `"a\0b"` 是合法 string-list 形式，不应删掉内嵌 NUL。
7. 用 libfdt 对真实 DTB 执行与启动路径相同的 open_into/setprop/pack 操作，写入测试 `/chosen` 的 bootargs 和 64 位 initrd 边界。合并后 6328 字节，compatible 列表完全一致、边界均正确；serial1/mmc0 alias 名和目标仍完整。测试 chosen 值是合成输入，不冒充本次 loader 的实际数据。

证据：`validation/results.json`、`object-sections.txt`、`narrow-symbols.txt`、`vmlinux.lds`、`narrow.elf`、`merged.dtb`；`of-device-image.dis` 保存相关 Image 反汇编。

## 父集成与后续验收

在父代理的权威 4043a15f 衍生集成树应用 `uevent-dtb-lifetime.patch`，与 eMMC 修改按文件合并；不要上传整个本地旧源码树。保持原 bootargs/initrd 交接代码。正式构建后运行更新的 `ci/verify-recovery.py`，必须检查新 `__recovery_dtb_start >= __init_end` 且 `__recovery_dtb_end <= _edata`，并保存该次 Image/hash/source-commit/nm。

授权的后续实机测试应确认：initrd 解包及 policy 加载仍成功；free_initmem 后 sysfs OF 字符串及 FDT 仍有效；ueventd coldboot 正常完成并生成 `/dev/.coldboot_done`；没有 `string_nocheck` Oops、ueventd signal 11、60 秒 coldboot 超时。保存完整日志和实际刷入 Image 的 hash 以解决当前产物与现场地址差异。**以上实机验收尚未执行。**

## 此次集成

此文前面的未提交状态描述准备阶段。此次将 DTB 持久段和 ADMA32 只读修复统一白名单集成到权威 4043a15f；不变更 SELinux 宽容策略。Actions 使用 recovery、benchmark=false，保留 ccache。真实构建结果另记录于 DTB-LIFETIME-BUILD.md，实机验收尚未执行。
