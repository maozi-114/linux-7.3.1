#!/usr/bin/env python3
"""Check final recovery config and linked raw Image on the Actions runner."""
from pathlib import Path
import json
import struct
import sys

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
HWSPINLOCK HWSPINLOCK_SPRD MISC_FILESYSTEMS'''.split()
missing = [(k, c.get('CONFIG_' + k)) for k in required if c.get('CONFIG_' + k) != 'y']
assert not missing, missing
for key in 'BLOCK MMC SCSI DRM FB USB_SUPPORT MODULES EFI ACPI RANDOMIZE_BASE'.split():
    assert c.get('CONFIG_' + key, 'n') == 'n', key
assert c['CONFIG_ARM64_RECOVERY_DTB_PATH'] == '"board/uws6152-recovery.dtb"'
assert c['CONFIG_PANIC_TIMEOUT'] == '5'
assert c['CONFIG_ARM64_VA_BITS'] == '48'
assert c['CONFIG_INITRAMFS_SOURCE'] == '""'
print(f'PASS: {len(required)} required builtins; XZ; VA48; panic5; repository DTB')
if len(sys.argv) < 3:
    sys.exit(0)
a = Path(sys.argv[2])
b = (a / 'Image').read_bytes()
dtb = (a / 'uws6152-recovery.dtb').read_bytes()
assert b[56:60] == b'ARMd', 'ARM64 Image magic'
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
assert nm['__recovery_dtb_end'] <= nm['_edata']
assert image_size == nm['_end'] - base
# libfdt.h implements fdt_setprop() as a static inline wrapper around
# fdt_setprop_namelen(); only the out-of-line implementation must be linked.
for key in ['fdt_open_into', 'fdt_setprop_namelen', 'fdt_pack']:
    assert key in nm, key
report = dict(raw_Image_bytes=len(b), image_size=image_size, text_offset=offset,
              flags=flags, dtb_start_offset=start, dtb_end_offset=end,
              dtb_bytes=len(dtb), source_commit=(a / 'source-commit.txt').read_text().strip())
(a / 'Image-validation.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
