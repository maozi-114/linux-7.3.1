HWC fix25 progress (2026-12-31)

Scope: existing drm-hwc-vndk28-candidate branch, existing workflow unchanged. EGL agent must not modify this branch. Current 4.14 composer PID 800; boot_id 804467f7-6850-40a8-baae-056098cc4c8d.

Tracing Init -79: all DRM initialization failures log their own branch; seq25 shows netlink create/bind followed by only ResourceManager -79. Last unlogged return is legacy hw_get_module(gralloc). IMG importer does not use ResourceManager::gralloc(), and none of the built backend callers use it. Testing RTLD_LOCAL namespace resolution before final minimal change.

Build: preserve r23c /tmp/android-ndk-r23c and all original flags; restore exact deployed build objects, compile resourcemanager.o and diagnostic probe only, final HWC link. No shared workflow changes. No kernel build/config commands. No service stop/restart, no reboot/flash, no new HAL open on 4.14.

Restrictions: 内核编译必须沿用已有、已验证的配置，禁止擅自运行 allnoconfig、alldefconfig、defconfig、mrproper、clean，或改用极简配置。新增驱动仅调整必需配置项，保留其余配置。
优先复用已有 ccache 和构建输出，保持工具链、缓存路径及编译参数稳定；检查缓存恢复与命中统计，失败时也保存可复用缓存。
驱动适配阶段只编译相关对象、目录或 .ko，禁止每轮重新构建 Image 或全内核。需要测试镜像时才执行必要的最终构建和链接。缓存缺失或构建依赖不全时，先查原因，禁止自动退回全量构建。
完整内核编译只能在远端进行，手机仅做小工具、单对象等有限验证。以上限制必须原样传递给子代理，并核对其实际执行命令，不能只听取完成报告。
