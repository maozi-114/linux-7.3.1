#!/usr/bin/env python3
"""Check final recovery config and linked raw Image on the Actions runner."""
from pathlib import Path
import json
import struct
import sys
import subprocess

config = Path(sys.argv[1])
c = dict(line.split('=', 1) for line in config.read_text().splitlines()
         if line.startswith('CONFIG_') and '=' in line)
required = '''UWS6152_PRODUCT_LOG ARM64 ARCH_SPRD ARM64_4K_PAGES ARM64_VA_BITS_48 ARM_PSCI_FW
ARM_GIC_V3 ARM_ARCH_TIMER COMMON_CLK SPRD_COMMON_CLK SPRD_SHARKL5_CLK
MFD_SYSCON OF OF_EARLY_FLATTREE OF_RESERVED_MEM ARCH_KEEP_MEMBLOCK LIBFDT
ARM64_RECOVERY_EMBEDDED_DTB BLK_DEV_INITRD RD_GZIP RD_LZ4 DECOMPRESS_LZ4
LZ4_DECOMPRESS RD_XZ DECOMPRESS_XZ XZ_DEC PSTORE PSTORE_RAM PSTORE_CONSOLE
PSTORE_PMSG TTY SERIAL_SPRD SERIAL_SPRD_CONSOLE SERIAL_EARLYCON PRINTK
COMPAT BINFMT_ELF BINFMT_SCRIPT PROC_FS SYSFS SHMEM TMPFS DEVTMPFS NET UNIX
FUTEX EPOLL CC_OPTIMIZE_FOR_SIZE CMDLINE_FROM_BOOTLOADER SPI SPI_SPRD_ADI
HWSPINLOCK HWSPINLOCK_SPRD MISC_FILESYSTEMS WATCHDOG WATCHDOG_CORE
SPRD_WATCHDOG WATCHDOG_HANDLE_BOOT_ENABLED WATCHDOG_SYSFS
BLOCK MMC MMC_BLOCK MMC_SDHCI MMC_SDHCI_PLTFM MMC_SDHCI_IO_ACCESSORS
MMC_SDHCI_SPRD_R11P1_RO EFI_PARTITION REGULATOR
SECURITY AUDIT INET SECURITY_NETWORK SECURITY_SELINUX SECURITY_SELINUX_DEVELOP
FS_POSIX_ACL TMPFS_POSIX_ACL TMPFS_XATTR UNIX98_PTYS NETWORK_SECMARK DRM DRM_SPRD DRM_MIPI_DSI DRM_PANEL DRM_PANEL_BRIDGE
DRM_PANEL_CHIPONE_CO5300 BACKLIGHT_CLASS_DEVICE GPIOLIB GPIO_SPRD GENERIC_PHY
PHY_SPRD_SHARKL5_DSI DRM_GEM_DMA_HELPER DRM_KMS_HELPER
INPUT INPUT_EVDEV INPUT_TOUCHSCREEN I2C I2C_SPRD TOUCHSCREEN_HYN_CST9217
PINCTRL PINCTRL_SPRD PINCTRL_SPRD_SHARKL5 IRQ_DOMAIN GPIOLIB_IRQCHIP
INPUT_KEYBOARD KEYBOARD_GPIO GPIO_EIC_SPRD MFD_SC27XX_PMIC GPIO_PMIC_EIC_SPRD
PACKET UNIX INET IPV6 IPV6_ROUTER_PREF IPV6_ROUTE_INFO IPV6_OPTIMISTIC_DAD IPV6_MULTIPLE_TABLES IPV6_SUBTREES IP_ADVANCED_ROUTER IP_MULTIPLE_TABLES INET_DIAG INET_TCP_DIAG INET_UDP_DIAG INET_DIAG_DESTROY XFRM XFRM_USER NETFILTER NETFILTER_ADVANCED NETFILTER_XTABLES NF_CONNTRACK NF_CONNTRACK_MARK NF_CONNTRACK_EVENTS NF_CT_NETLINK NF_NAT IP_NF_IPTABLES IP_NF_FILTER IP_NF_TARGET_REJECT IP_NF_NAT IP_NF_TARGET_MASQUERADE IP_NF_MANGLE IP_NF_RAW IP6_NF_IPTABLES IP6_NF_FILTER IP6_NF_TARGET_REJECT IP6_NF_MANGLE IP6_NF_RAW IP6_NF_NAT IP6_NF_TARGET_MASQUERADE NETFILTER_XT_MARK NETFILTER_XT_CONNMARK NETFILTER_XT_MATCH_ADDRTYPE NETFILTER_XT_MATCH_BPF NETFILTER_XT_MATCH_COMMENT NETFILTER_XT_MATCH_CONNTRACK NETFILTER_XT_MATCH_CONNMARK NETFILTER_XT_MATCH_MARK NETFILTER_XT_MATCH_OWNER NETFILTER_XT_MATCH_POLICY NETFILTER_XT_MATCH_QUOTA NETFILTER_XT_MATCH_STATE NETFILTER_XT_MATCH_MULTIPORT NETFILTER_XT_TARGET_CONNMARK NETFILTER_XT_TARGET_IDLETIMER NETFILTER_XT_TARGET_LOG NETFILTER_XT_TARGET_NFLOG NETFILTER_XT_TARGET_TCPMSS BPF_SYSCALL BPF_JIT CGROUP_BPF NET_SCHED NET_CLS NET_CLS_ACT NET_SCH_INGRESS NET_CLS_BPF NET_ACT_BPF NETFILTER_XTABLES_LEGACY IP_NF_IPTABLES_LEGACY IP6_NF_IPTABLES_LEGACY
EXT4_FS EXT4_FS_SECURITY CGROUPS MEMCG MEMCG_V1 PAGE_COUNTER EVENTFD SLAB_OBJ_EXT VM_EVENT_COUNTERS CPUSETS CPUSETS_V1 BLK_CGROUP BLK_DEV_THROTTLING
NAMESPACES SECCOMP SECCOMP_FILTER
ANDROID_BINDER_IPC IKCONFIG IKCONFIG_PROC F2FS_FS F2FS_FS_XATTR F2FS_FS_SECURITY
FS_ENCRYPTION FS_ENCRYPTION_INLINE_CRYPT BLK_INLINE_ENCRYPTION
BLK_INLINE_ENCRYPTION_FALLBACK FS_VERITY QUOTA QFMT_V2 FUSE_FS MD BLK_DEV_DM
TRUSTY TRUSTY_VIRTIO TRUSTY_VIRTIO_IPC VIRTIO_MENU VIRTIO CRYPTO_AES CRYPTO_CBC CRYPTO_CTS CRYPTO_XTS'''.split()
missing = [(k, c.get('CONFIG_' + k)) for k in required if c.get('CONFIG_' + k) != 'y']
assert not missing, missing
for key in 'SCSI FB USB_SUPPORT MODULES EFI ACPI RANDOMIZE_BASE MMC_CQHCI MMC_HSQ PM MMC_SDHCI_SPRD'.split():
    assert c.get('CONFIG_' + key, 'n') == 'n', key
assert c['CONFIG_ARM64_RECOVERY_DTB_PATH'] == '"board/uws6152-recovery.dtb"'
assert c['CONFIG_LSM'] == '"selinux"'
assert c.get('CONFIG_SECURITY_SELINUX_BOOTPARAM', 'n') == 'n'
assert {'enforcing=0', 'androidboot.selinux=permissive'} <= set(c['CONFIG_CMDLINE'].strip('"').split())
assert c['CONFIG_WATCHDOG_OPEN_TIMEOUT'] == '0'
assert c['CONFIG_PANIC_TIMEOUT'] == '5'
assert c['CONFIG_LOCALVERSION'] == '"-logpersist-v1"'
assert 'initcall_debug' not in c['CONFIG_CMDLINE'].strip('"').split()
assert 'panic=5' in c['CONFIG_CMDLINE'].strip('"').split()
assert 'swiotlb=32768' in c['CONFIG_CMDLINE'].strip('"').split()
# Execute actual recovery_prepare_fdt(), not just a configuration string check.
subprocess.run([sys.executable, str(Path(__file__).with_name('test-recovery-bootargs.py')), str(config)], check=True)
assert c['CONFIG_ARM64_VA_BITS'] == '48'
assert c['CONFIG_INITRAMFS_SOURCE'] == '""'
print(f'PASS: {len(required)} required builtins; XZ; VA48; panic5; repository DTB')
if len(sys.argv) < 3:
    sys.exit(0)
a = Path(sys.argv[2])
b = (a / 'Image').read_bytes()
dtb = (a / 'uws6152-recovery.dtb').read_bytes()
# Validate the actual compiled DTB, including the real gate provider.
def dtget(path, prop, kind='x'):
    return subprocess.check_output(['fdtget', '-t', kind,
        str(a / 'uws6152-recovery.dtb'), path, prop], text=True).strip()
assert dtget('/trusty', 'compatible', 's') == 'android,trusty-smc-v1'
assert dtget('/trusty/irq', 'compatible', 's') == 'android,trusty-irq-v1'
assert dtget('/trusty/virtio', 'compatible', 's') == 'android,trusty-virtio-v1'
assert dtget('/trusty/irq', 'interrupt-ranges') == '10 1f 0 20 df 1'
ke = '/soc/aon/spi@32100000/pmic@0/gpio@280' 
ka = '/soc/aon/gpio@320200a0'
assert dtget(ke, 'compatible', 's') == 'sprd,sc2730-eic'
assert dtget(ke, 'reg') == '280'
assert dtget(ke, 'interrupts') == '4 4'
assert dtget(ka, 'compatible', 's') == 'sprd,sharkl5-eic-async'
assert dtget(ka, 'reg') == '0 320200a0 0 20 0 320300a0 0 20 0 322300a0 0 20 0 322700a0 0 20'
assert dtget(ka, 'interrupts') == '0 48 4'
for key, ctl, pin, code in [('key-power', ke, '1', '74'), ('key-ai', ka, '2', '43')]:
    kp = '/gpio-keys/' + key
    assert dtget(kp, 'gpios').split() == [dtget(ctl, 'phandle'), pin, '1']
    assert dtget(kp, 'linux,code') == code
    assert dtget(kp, 'debounce-interval') == '2'
assert dtget('/soc/ap-ahb/dpu@20300000', 'compatible', 's') == 'sprd,sharkl5-dpu-lite-r2p0'
assert dtget('/soc/ap-ahb/dsi@20400000', 'compatible', 's') == 'sprd,sharkl5-dsi-host'
assert dtget('/soc/ap-ahb/dsi@20400000/panel@0', 'compatible', 's') == 'chipone,co5300-uws6152'
assert dtget('/soc/aon/gpio@32070000', 'interrupts') == '0 3d 4'
assert dtget('/soc/ap-ahb/dpu@20300000', 'assigned-clock-rates') == '16e36000 c35000'
tbus = '/soc/ap-apb/i2c@70600000'
touch = tbus + '/touchscreen@5a'
assert dtget('/aliases', 'i2c3', 's') == tbus
assert dtget(tbus, 'compatible', 's') == 'sprd,sharkl5-i2c'
assert dtget(tbus, 'reg') == '0 70600000 0 100'
assert dtget(tbus, 'interrupts') == '0 e 4'
assert dtget(tbus, 'clock-frequency') == '61a80'
assert dtget(tbus, 'clock-names', 's') == 'enable i2c source'
assert dtget(tbus, 'clocks').split() == [
    dtget('/soc/apapb-gate', 'phandle'), 'c',
    dtget('/soc/clock-controller@20200000', 'phandle'), '7',
    dtget('/ext-26m', 'phandle')]
assert dtget(touch, 'compatible', 's') == 'hyn,cst9217'
assert dtget(touch, 'reg') == '5a'
assert dtget(touch, 'interrupts') == '90 1'
assert dtget(touch, 'interrupt-parent') == dtget('/soc/aon/gpio@32070000', 'phandle')
assert dtget(touch, 'reset-gpios').split() == [dtget('/soc/aon/gpio@32070000', 'phandle'), '91', '1']
assert dtget(touch, 'touchscreen-size-x') == '19a'
assert dtget(touch, 'touchscreen-size-y') == '1f6'
for prop in ['touchscreen-inverted-x', 'touchscreen-inverted-y']:
    dtget(touch, prop)
assert dtget(touch, 'pinctrl-names', 's') == 'default'
pc = '/soc/aon/pinctrl@32450000'
assert dtget(pc, 'compatible', 's') == 'sprd,sharkl5-pinctrl'
assert dtget(pc, 'reg') == '0 32450000 0 10000'
assert dtget(touch, 'pinctrl-0').split() == [dtget(pc + '/touch-irq', 'phandle'), dtget(pc + '/touch-reset', 'phandle')]
for node, pin in [('touch-irq', 'SHARKL5_EXTINT0'), ('touch-reset', 'SHARKL5_EXTINT1')]:
    assert dtget(pc + '/' + node, 'pins', 's') == pin
    assert dtget(pc + '/' + node, 'function', 's') == 'func4'
w = '/soc/watchdog@322f0000' 
assert dtget(w, 'compatible', 's') == 'sprd,sharkl5-wdt'
assert dtget(w, 'reg') == '0 322f0000 0 10000'
assert dtget(w, 'interrupts') == '0 4f 4'
assert dtget(w, 'timeout-sec') == 'c'
assert dtget(w, 'status', 's') == 'okay'
assert dtget(w, 'clock-names', 's') == 'enable rtc_enable'
clocks = dtget(w, 'clocks').split()
assert len(clocks) == 4 and clocks[1::2] == ['37', '41']
gate = '/soc/aonapb-gate'
assert dtget(gate, 'compatible', 's') == 'sprd,sharkl5-aon-gate'
assert clocks[0] == clocks[2] == dtget(gate, 'phandle')
e = '/soc/ap-apb/sdio@71400000'
assert dtget(e, 'compatible', 's') == 'sprd,sdhc-r11p1'
assert dtget(e, 'reg') == '0 71400000 0 1000'
assert dtget(e, 'interrupts') == '0 a 4'
assert dtget(e, 'status', 's') == 'okay'
assert dtget(e, 'bus-width') == '1'
assert dtget(e, 'max-frequency') == '17d7840'
assert dtget(e, 'clock-names', 's') == 'sdio_clk sdio_clk_source sdio_ahb_enable'
for prop in ['sprd,legacy-mmc-rw', 'sprd,preserve-boot-power', 'non-removable', 'no-sd', 'no-sdio']:
    dtget(e, prop)
props = subprocess.check_output(['fdtget', '-p', str(a / 'uws6152-recovery.dtb'), e], text=True).split()
assert 'sprd,diagnostic-pio-read-only' not in props
assert not set(props) & {'mmc-hs200-1_8v', 'mmc-hs400-1_8v', 'cap-mmc-highspeed', 'vmmc-supply', 'vqmmc-supply', 'pinctrl-0'}
ec = dtget(e, 'clocks').split()
assert ec == [dtget('/soc/clock-controller@20200000', 'phandle'), '14',
              dtget('/soc/pll1', 'phandle'), '0',
              dtget('/soc/apapb-gate', 'phandle'), '19']
assert dtget('/soc/pll1', 'compatible', 's') == 'sprd,sharkl5-g3-pll'
assert dtget('/soc/pmu-gate', 'compatible', 's') == 'sprd,sharkl5-pmu-gate'
assert dtget('/aliases', 'mmc0', 's') == e
assert b[56:60] == b'ARMd', "ARM64 Image magic"
offset, image_size, flags = struct.unpack_from('<QQQ', b, 8)
nm = {}
for line in (a / 'vmlinux.nm').read_text().splitlines():
    fields = line.split()
    if len(fields) == 3:
        try:
            nm[fields[2]] = int(fields[0], 16)
        except ValueError:
            pass
base = nm['_text']
start = nm['__recovery_dtb_start'] - base
end = nm['__recovery_dtb_end'] - base
assert start % 8 == 0 and b[start:start + len(dtb)] == dtb
assert start + len(dtb) <= end <= len(b) <= image_size
assert 0 < end - start <= 2 * 1024 * 1024, 'ARM64 FDT size limit'
assert nm['__recovery_dtb_end'] <= nm['_edata']
assert nm['__init_end'] <= nm['__recovery_dtb_start'], \
    'live OF strings must survive free_initmem()'
assert image_size == nm['_end'] - base
# libfdt.h implements fdt_setprop() as a static inline wrapper around
# fdt_setprop_namelen(); only the out-of-line implementation must be linked.
for key in ['trusty_probe', 'trusty_irq_probe', 'trusty_encode_page_info', 'trusty_virtio_probe', 'tipc_virtio_probe', 'tipc_ioctl', 'fdt_open_into', 'fdt_setprop_namelen', 'fdt_pack', 'r11p1_probe', 'mmc_init_card']:
    assert key in nm, key
# Early-boot path: the loader FDT is the only FDT mapped by the initial
# idmap/__pi_early_map_kernel(); the embedded blob is picked up later in
# setup_machine_fdt() through the normal FIX_FDT fixmap path.
for key in ['__pi_early_map_kernel', '__pi_map_fdt', 'fixmap_remap_fdt',
            'early_fixmap_init', '__set_fixmap', '__fdt_pointer',
            'recovery_loader_fdt', 'selinux_init', 'init_sel_fs',
            'selinux_null', '__recovery_dtb_start',
            '__recovery_dtb_end', 'early_init_dt_scan']:
    assert key in nm, key
assert nm['__recovery_dtb_start'] < nm['__recovery_dtb_end'] <= nm['_edata']
# Raw early trace must stay off: it overwrites the standard pmsg zone.
assert c.get('CONFIG_ARM64_RECOVERY_EARLY_TRACE', 'n') == 'n'
trace_enabled = False
assert 'recovery_early_trace' not in nm
assert bytes.fromhex('afe886d24faaa8f26f08c6f20f26e6f2') not in b
assert b'logpersist-v1: stage=loader-fdt-ready' in b
assert b'-logpersist-v1' in b
assert b'ignore_loglevel initcall_debug' not in b
p = '/reserved-memory/pstore@9efc0000'
for prop, value in [('reg', '0 9efc0000 0 40000'), ('record-size', '8000'),
                    ('console-size', '8000'), ('pmsg-size', '8000'), ('max-reason', '4')]:
    assert dtget(p, prop) == value, prop
# Verify the actual linked DMA transport and diagnostic messages, not old PIO text.
for key in ['r11p1_dma_mask', 'sdhci_prepare_dma', 'sdhci_setup_host', '__sdhci_add_host']:
    assert key in nm, key
for marker in [b'experimental R11P1 ADMA2-32 %s:', b'DMA ready: ADMA2-32',
               b'EXT_CSD DMA: used=%u mode=ADMA2-32',
               b'ADMA2-32/V4 setup failed; no PIO fallback']:
    assert marker in b, marker
assert 'product_log_thread' in nm
assert b'uws6152-product-log: stopped' in b
assert b'dropped_records=' in b
assert b'legacy RW' in b
assert b'diagnostic RO' in b
assert b'R11P1 diagnostic rejected CMD%u' in b
assert b'experimental R11P1 PIO RO:' not in b
assert b'enforcing=0 androidboot.selinux=permissive' in b
print('trace markers:', trace_enabled)
report = dict(raw_Image_bytes=len(b), image_size=image_size, text_offset=offset,
              flags=flags, dtb_start_offset=start, dtb_end_offset=end,
              dtb_bytes=len(dtb), dtb_reserved_bytes=end - start,
              init_end_offset=nm['__init_end'] - base,
              edata_offset=nm['_edata'] - base,
              dtb_survives_free_initmem=nm['__init_end'] <= nm['__recovery_dtb_start'],
              emmc_transport='ADMA2-32 normal legacy MMC RW; no PIO fallback',
              early_trace=trace_enabled,
              early_trace_symbol=nm.get('recovery_early_trace'),
              source_commit=(a / 'source-commit.txt').read_text().strip())
(a / 'Image-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
