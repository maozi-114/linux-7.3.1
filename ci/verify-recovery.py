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
required = '''ARM64 ARCH_SPRD ARM64_4K_PAGES ARM64_VA_BITS_48 ARM_PSCI_FW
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
FS_POSIX_ACL TMPFS_POSIX_ACL TMPFS_XATTR UNIX98_PTYS NETWORK_SECMARK'''.split()
missing = [(k, c.get('CONFIG_' + k)) for k in required if c.get('CONFIG_' + k) != 'y']
assert not missing, missing
for key in 'SCSI DRM FB USB_SUPPORT MODULES EFI ACPI RANDOMIZE_BASE MMC_CQHCI MMC_HSQ PM MMC_SDHCI_SPRD'.split():
    assert c.get('CONFIG_' + key, 'n') == 'n', key
assert c['CONFIG_ARM64_RECOVERY_DTB_PATH'] == '"board/uws6152-recovery.dtb"'
assert c['CONFIG_LSM'] == '"selinux"'
assert c.get('CONFIG_SECURITY_SELINUX_BOOTPARAM', 'n') == 'n'
assert {'enforcing=0', 'androidboot.selinux=permissive'} <= set(c['CONFIG_CMDLINE'].strip('"').split())
assert c['CONFIG_WATCHDOG_OPEN_TIMEOUT'] == '0'
assert c['CONFIG_PANIC_TIMEOUT'] == '5'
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
for prop in ['sprd,diagnostic-pio-read-only', 'sprd,preserve-boot-power', 'non-removable', 'no-sd', 'no-sdio']:
    dtget(e, prop)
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
for key in ['fdt_open_into', 'fdt_setprop_namelen', 'fdt_pack', 'r11p1_probe', 'mmc_init_card']:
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
# Stage markers: the diagnostic recovery fragment requests them, so a missing
# symbol means Kconfig dropped the option and must fail the build.
assert c.get('CONFIG_ARM64_RECOVERY_EARLY_TRACE') == 'y', \
    'recovery fragment requests ARM64_RECOVERY_EARLY_TRACE=y'
trace_enabled = True
if trace_enabled:
    assert 'recovery_early_trace' in nm, 'early trace helper missing'
    # "E7REC001" magic as emitted by arch/arm64/kernel/head.S (movz/movk x15).
    magic = bytes.fromhex('afe886d24faaa8f26f08c6f20f26e6f2')
    assert b.count(magic) == 1, 'early trace magic sequence count'
    # 0x43474244 "DBGC" persistent_ram_buffer signature (w13 and w11 forms).
    for sig in ('8d488852ed68a872', '8b488852eb68a872'):
        assert bytes.fromhex(sig) in b, sig
    # Stage call sites: mov w9,#N immediately followed by a bl.
    for stage, mov in ((1, 0x52800029), (2, 0x52800049), (3, 0x52800069),
                       (4, 0x52800089)):
        needle = struct.pack('<I', mov)
        found = False
        pos = b.find(needle)
        while pos >= 0:
            word = struct.unpack_from('<I', b, pos + 4)[0]
            if word & 0xFC000000 == 0x94000000:
                found = True
                break
            pos = b.find(needle, pos + 1)
        assert found, f'no bl call site for early trace stage {stage}'
# Verify the actual linked DMA transport and diagnostic messages, not old PIO text.
for key in ['r11p1_dma_mask', 'sdhci_prepare_dma', 'sdhci_setup_host', '__sdhci_add_host']:
    assert key in nm, key
for marker in [b'experimental R11P1 ADMA2-32 RO:', b'DMA ready: ADMA2-32',
               b'EXT_CSD DMA: used=%u mode=ADMA2-32',
               b'ADMA2-32/V4 setup failed; no PIO fallback']:
    assert marker in b, marker
assert b'experimental R11P1 PIO RO:' not in b
assert b'enforcing=0 androidboot.selinux=permissive' in b
print('trace markers:', trace_enabled)
report = dict(raw_Image_bytes=len(b), image_size=image_size, text_offset=offset,
              flags=flags, dtb_start_offset=start, dtb_end_offset=end,
              dtb_bytes=len(dtb), dtb_reserved_bytes=end - start,
              init_end_offset=nm['__init_end'] - base,
              edata_offset=nm['_edata'] - base,
              dtb_survives_free_initmem=nm['__init_end'] <= nm['__recovery_dtb_start'],
              emmc_transport='ADMA2-32 read-only; no PIO fallback',
              early_trace=trace_enabled,
              early_trace_symbol=nm.get('recovery_early_trace'),
              source_commit=(a / 'source-commit.txt').read_text().strip())
(a / 'Image-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
