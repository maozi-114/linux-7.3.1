# UWS6152 Linux 7.3 / Android 图形移植交接日志

更新时间：2026-12-31 18:36 +08:00 之后。本文记录已完成工作、证据边界、当前部署和后续入口。没有宣称显示已出图。最新设备已返回原 4.14.98。

## 当前结论与下一步

1. PVR DDK 1.13、固件、ION compatibility、160 字节 gralloc handle、真实 PRIME / AddFB2 / release 已实机通过，最新同轮 12/12，`RESULT failures=0`。
2. DRM HWC 已越过 ResourceManager -79 和 Composer mapper 获取失败。最新日志尾部出现 `onComposerHalHotplug(0, connected)`，Composer 可创建 client；SF 因 EGL context 失败退出后 Composer 清理 client。不能把最终清理当作初始 mapper 失败。
3. EGL 仍未修复。真实 7.3 / UM1.13 探针：initialize 成功；`eglBindAPI(0x30a0)` 返回 false / `0x300c EGL_BAD_PARAMETER`；无 config 的 ES3/ES2、不带 priority/HIGH/MEDIUM 六组均返回 NULL / `0x3004 EGL_BAD_ATTRIBUTE`；后续 ChooseConfig 仍崩溃。没有足够依据归因为 ES3、priority、protected 或单一 ABI 问题。
4. 方向：继续修 Vendor EGL 配套加载/兼容入口，必要时写 shim；不重写整套 EGL。先逆向 system libEGL → IMG wrapper → libIMGegl 的入口、参数及初始化状态，追 ChooseConfig 的 NULL 对象。BAD_ATTRIBUTE 发生在 BindAPI 失败后，不能单独认定 context 属性不兼容。

## 不可违反的操作约束

- 修复写进通用 Vendor，兼容原版 GSI，不针对某个 DSU 构建号定点打补丁；不升级全局 VNDK。
- 当前原 boot 保留。测试只用 recovery，用户手动进入；禁止自动 reboot recovery、写 misc、改 U-Boot、DTB p31、DTBO p32、system/product。
- 不停止现有 SF/composer、不打开测试 HWC、不启动第二个真实 composer。加载探针必须受限且与服务隔离。部署前备份，校验 SHA、原服务 PID，最终 Vendor ro。
- 不修改 capture 的路径、轮转、rc、recorder；之前只获准改内核 gate。不得额外清理用户存储。

以下编译限制必须原样传递给子代理，并核对实际执行命令，不能只听取完成报告：

内核编译必须沿用已有、已验证的配置，禁止擅自运行 allnoconfig、alldefconfig、defconfig、mrproper、clean，或改用极简配置。新增驱动仅调整必需配置项，保留其余配置。

优先复用已有 ccache 和构建输出，保持工具链、缓存路径及编译参数稳定；检查缓存恢复与命中统计，失败时也保存可复用缓存。

驱动适配阶段只编译相关对象、目录或 .ko，禁止每轮重新构建 Image 或全内核。需要测试镜像时才执行必要的最终构建和链接。缓存缺失或构建依赖不全时，先查原因，禁止自动退回全量构建。

完整内核编译只能在远端进行，手机仅做小工具、单对象等有限验证。以上限制必须原样传递给子代理，并核对其实际执行命令，不能只听取完成报告。

## 项目与设备

- 仓库 maozi-114/linux-7.3.1；内核 android-work；GPU gpu/ums312-ddk113-linux73；HWC drm-hwc-vndk28-candidate。
- 本地 `/var/minis/workspace/kernel-port`；Android 原源码 `/data/local/tmp/ksrc/android_uws6152_4.14.98-test`。
- 设备 ums312 / uws6152，compatible sprd,uws6152，3xA55+1xA75；原 4.14.98、Android12 SDK31，Vendor VNDK28，主要 Composer2.1 / Allocator2.0 / Mapper2.0。
- `device_io.py` 经 android-shizuku-cli 提供 run/sh/download/upload_parallel。upload_parallel 需要 parts_dir；不要打印设备凭据、环境密钥或 GitHub token。
- GPU：GE8300，BVNC 22.102.54.38；DDK1.13@5776728，原 UM1.10@5307123。
- `/dev/dri/card0` PVR；card1 SPRD 显示；renderD128 GPU。按驱动身份/KMS能力选择，不能硬编码卡号。
- 屏 410x502，CO5300；DPU-lite-r2p0 / DSI r3p1 / SharkL5 DPHY；触摸 CST9217。

## 已完成内核里程碑

- eMMC R11P1 CMD23 计数与 AutoCMD23 冲突修复；ADMA2-32。
- F2FS / userdata、second-stage init、显示设备注册、触摸、按键、Trusty 通信、网络/cgroup 基础推进。Trusty 可通讯但 keymaster INVALID_KEY_BLOB(-33)未全部解决；不要扩大网络功能验证结论。
- Trusty 已验证配置 `/var/minis/workspace/kernel-port/trusty-port/artifact/kernel.config`，SHA256 `ff20a6e8e612fbf82a185e7a8ceec9413e6d978ce0f1a0835cd25713cd0e2d3e`。
- GPU 对象 run52884164571 / commit1a2c46f35b2ad71de0c5da1cb672c8e9597b3fc2，128对象，ccache81.86%。GPU Image run52892700975，commit4011794640c58989d5b1d519153ab76cd3433758，仅新增 REGULATOR_SC2730，ccache约99.46%。
- PVR open `FOP_UNSIGNED_OFFSET` 修复 commitab7ff4c61690977a57c9d5a8b857bc77e54cc367；真实寄存器BVNC、RGX注册和固件加载通过。
- ION compat：保留SUPPORT_ION=0 / DMABUF bridge，提供真实CMA dma-buf、SG map/unmap、cache sync、32/64 ioctl、fd生命周期；补 arch_sync_dma_flush 屏障；真实支持 workload estimation，不绕过KM/UM兼容检查。
- 最终 ION run52907259596，Image SHA `9f33d175e5d97b38795a41877ab260ec7cf78288db8da2af746f9dbb5b1da5cb`，ccache3341/3403=98.18%。此后本轮只编用户态工具，未编内核。

## 当前 recovery 与回滚

- recovery `/dev/block/mmcblk0p3` 41943040字节，原header v1/page2048/recovery_dtbo6361。
- 原boot mmcblk0p30 SHA `ef4977c64f6dd694a1320b7f56874c027d9452f1f1fa47d58f9af8f291e14cf0`。
- 原recovery SHA `48695f178aab0c2daf33db5a638ef6ff51c497405190de47ae924434a6293219`，备份 `/data/local/tmp/uws6152-kernel-test/recovery-original.img`。
- 最新已知 recovery `/data/local/tmp/gpu-ion-compat-candidate/recovery-gpu-ion-compat.img` SHA `a1439d1f03e03b904493a8586b600d23455296bd9f2f82324e6fc31de930a018`；manifest `/var/minis/shared/kernel-port/gpu-ion-compat/manifest.json`。
- 必须沿用原recovery header/DTBO，magiskboot unpack/repack -n，解包逐字节核对 Image；不能用boot底板冒充。
- 用户手动进入recovery后约120–150秒再返回原系统取证；早期GPU/DRM注册不等于SF就绪。
- 恢复入口：`/cache/gpu-um110-rollback/restore-twrp.sh`、`/cache/drm73-hwc-full-backup/restore-twrp.sh`、`/cache/drm73-install-backup/restore-drm73.sh`。TWRP先挂Vendor。

## GPU 用户态与导入 ABI

- 来源 `/sdcard/Download/_20261127.zip` 的 Rogue DDK，备用Vendor `/sdcard/TWRP/BACKUPS/17552733645699/1969-vndk30/vendor.ext4.win`。该完整VNDK30 Vendor已由用户确认在4.14.199绝大多数HAL正常，不要再误描述成完全未知组合。当前选择先打通显示，尚未整换Vendor/VNDK。
- 配套UM位于 `/vendor/etc/gpu-um113/`，`gpu_um113.rc` early-fs同步执行boot-select，按内核切换；4.14原1.10保留。16 ELF + 2固件早期48次隔离链接仅证明依赖符号，不能代替GPU实测。
- 160字节handle：version12，2fds，35ints；fd0像素、fd1 metadata，116/120为type数组[1,2]，124第三type、128 count、136 layer。decoder只接受已证明的有限线性单层RGB，严格检查metadata/FBC/offset/usage/fd边界；拒绝未知分支。PRIME只用fd0。
- 修过dma-buf lseek误用：SEEK_CUR不可用，改零偏移SEEK_END/SET；加入真实语义回归。
- 目录 `drm-hwc-port/abi160`；run52924786551 / commitcee9df6c5dc077a4d51205c211d3091b3b3c91f1；seq25和最新ffcc37b6同轮均12组decode/PRIME/AddFB2/release全过。

## HWC 两次用户态修复

### ResourceManager -79

IMG backend不使用尾部legacy hw_get_module(gralloc)，该多余加载返回-79。移除该依赖，保留AddDrmDevice/connector/plane/uevent必要失败；mock覆盖成功、-13/-79传播、无显示失败，不是实机DRM mock成功冒充。

- run52935528029，commit018e0f0a6c5b22a2ca2fe45beed4d65b192f20ee。
- 当前 `/vendor/lib64/hw/hwcomposer.drm_img.so` 273016字节，SHA `b6af37cc4c6d15a28dc79ade17620d6059e98f949d4cb138a4fcea81c0e62f87`。
- 旧276160字节 SHA `ba4ee39021bc9c55e5ef2477464e5db0f854bc16c7d62495fc49c1809e451a9e`。
- 备份 `/cache/drm-hwc-fix25-52935528029-backup/restore.sh`。
- RTLD_NOW|LOCAL只加载成功，HMI存在；未HAL open。显式SPHAL在vendor域缺android_get_exported_namespace，不能声称该路径通过。

### Composer mapper/gralloc获取失败

seq26：ResourceManager已完成1个显示，Composer mapper拿不到gralloc。selector末尾 `dlsym(RTLD_NEXT,"hw_get_module")` 在RTLD_LOCAL加载环境无法解析实际libhardware，曾实测 selector rc=-79，但直接libhardware rc=0。

修复 `service_select.c`：显式 `dlopen("libhardware.so",RTLD_NOW|RTLD_LOCAL)` 后从handle dlsym，并拒绝指向自身的递归。保留按内核及进程env选择HWC策略。

- 本地仅编selector shared object；复用clang --target=aarch64-linux-android28 / lld 和既有Bionic DSOs，没有内核命令。
- `fix26/build-local.py` 用最小ABI声明头编译，需后续维护时核对真实Android ABI；struct utsname 6x65，hw_module仅读取到methods。实际已跑Composer原路径/SELinux域隔离probe。
- 真实隔离probe输出 `LOCAL_HWC_SELECTOR_GRALLOC rc=0 id=gralloc` 和 `LOCAL_HWC_DIRECT_GRALLOC rc=0 id=gralloc`。
- 已部署 `/vendor/lib64/libdrm_hwc_select.so` SHA `9831bc1966a3853a9c9fdde0e503325d933bea44a7b2725181f88f0824464e1c`。
- 本次部署时原SF PID1105、composer805保持，Vendor ro；capture和HWC摘要不变。
- 最新7.3日志尾部Composer PID837能创建client并通知hotplug；SF退出后销毁client并final present。只证明控制链进展，不代表真实画面提交成功。

## EGL 探针和最新错误

独立文件 `/vendor/bin/egl73-diagnostic/{egl73_probe,egl73-launch,egl73-boot.sh}`；rc `/vendor/etc/init/egl73-diagnostic.rc`。

- post-fs异步oneshot，7.3 gate，cache挂载最多15秒、runtime/linkerconfig最多5秒、probe KILL40秒、service65秒；每boot_id原子mkdir仅一次，不在4.14执行，不改capture。
- launcher先setns(init mount)取得配套UM bind，再unshare/MS_PRIVATE，确认私有namespace后，把探针私有bind到/system/bin/surfaceflinger取system linker配置；执行的是probe而不是真SF。校验1.13三个关键bind，缺配套拒绝。
- 用libdl_android取SPHAL namespace。4.14原1.10基线ES3/high、surfaceless makeCurrent和ES2/3矩阵成功；仅证明该基线。设备Permissive，不可推广为Enforcing通过。
- seq26崩溃栈：libIMGegl offset0x190b4 →0x1c1b8 →IMGeglChooseConfig+3812 →system eglChooseConfigImpl+544 →probe entry+2032，NULL+0x10。
- 前报告“打印extensions后崩故可能bindAPI”不准确；栈证实ChooseConfig。输出缓冲使中间日志丢失。
- 最新改动仅把无config context测试提前至ChooseConfig前并flush，未修IMG枚举崩溃。应称增强取得真实错误，不能称EGL修复。
- 当前probe SHA `49984da9f0a5e6a8d24454c42126ea855dee0899a50d82d288f9a9d4f5c3a837`；launcher SHA `fe6aec9c80de4f15243a3c28fdcdc9015708294175f26f29cedfb3cd2629760a`。
- 源 `gpu-port/egl-fix/egl73_probe.c`；clang --target=aarch64-linux-android28 -fuse-ld=lld -nostdlib -fPIE -pie -O2 -Wall -Wextra -Werror -Wl,-e,_start -Wl,--dynamic-linker=/system/bin/linker64，链接既有libc/libdl。stdio使用真实不透明FILE声明，非假布局。

最新boot `ffcc37b6-e608-490b-8e80-2d839293014c`：

```text
INITIALIZE ok=1 version=1.4 error=0x3000
BIND_API ok=0 error=0x300c
FLAGS no_config=1 protected=0 priority_high=0x3101 realtime=0 surfaceless=1
ES3 / ES2 x no priority / HIGH / MEDIUM:
RESULT pre-config-no-config context=0x0 error=0x3004
CHOOSE_CONFIG_BEGIN
EGL73_EXIT=138
```

必须核查为何合法API枚举被拒、libIMGegl内部对象为空；错误码不是最终根因。不能因为initialize成功就证明整个UM一致，也不能因为无priority失败就任意禁ES3。

## 最新证据位置、回滚及日志陷阱

- 最新本地：`gpu-port/test-latest-1804/{egl,logcat,logcat-prev,kernel,state}.txt`；拉取脚本 `gpu-port/check-latest.py`。
- 设备同轮EGL `/cache/egl73/ffcc37b6-e608-490b-8e80-2d839293014c/log`；同轮PRIME `/cache/drm73-diagnostic/ffcc37b6-e608-490b-8e80-2d839293014c/allocator-prime.log`。
- `/cache/dsu-bootlog/logcat.txt` 含跨轮累积；头部仍有旧atomic cap/-79/mapper失败。必须按尾部时段、boot独立目录、模块SHA交叉核对，禁止只head搜索结果误报回退。
- 另有DRM目录9e09b38f等，不能混同ffcc EGL轮次。当前系统已回4.14。
- 本轮两个文件旧副本 `/cache/graphics-fix26-backup/{libdrm_hwc_select.so,egl73_probe}`，回滚 `/cache/graphics-fix26-backup/restore.sh`；恢复只覆盖两文件、sync、Vendor恢复ro，无重启。
- 更早EGL新增文件回滚 `/cache/egl73-install-backup/restore-egl73.sh`。
- capture gate仅7.3.1/7.3.1-*/7.3.1+，其余不改。序号19–26历史本地目录保留；最新目录命名1804是拉取时间，不代表可靠seq27编号。

## 后续工作顺序与禁止误报

1. 保留已通过PRIME和HWC selector修复，不重复改handle或全内核构建。
2. 逆向实际1.13 libEGL wrapper/libIMGegl的BindAPI和ChooseConfig调用，对照配套库、平台WSI/服务初始化。优先发现共同状态或ABI问题，再最小Vendor修复。
3. 仅在明确证据支持时写shim，兼容原版GSI；不修改标准合法枚举来蒙混、不伪造成功返回、不全局升级VNDK。
4. 当前4.14只能验证原1.10基线和受限只加载；真正1.13 context/GPU验证需用户手动7.3启动。禁止私自重启。
5. 修复完成才让用户下一轮测试，给准确部署SHA和待验证点；不能把增强probe、mock或拒绝测试算作出图。
6. 子代理曾反复因kndnadi.org连接超时失败；resume返回0时不要继续声称在运行。父代理已直接完成fix26；检查实际文件/证据，不重复CI。

本文是日志交接，不触发内核构建。附带源码与小型证据快照供接手者审阅；受保护Vendor二进制、完整用户日志和凭据不上传。
