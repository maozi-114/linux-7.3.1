#!/usr/bin/env python3
"""Exercise the real embedded-FDT implementation using the final Kconfig policy."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
root = Path(__file__).resolve().parents[1]
config = Path(sys.argv[1]).read_text().splitlines()
line, = [s for s in config if s.startswith('CONFIG_CMDLINE=')]
policy = shlex.split(line.split('=', 1)[1])[0]
args = shlex.split(policy)
assert [s for s in args if s.startswith('swiotlb=')] == ['swiotlb=32768']
assert args[-1] == 'swiotlb=32768'
assert not any(s == 'CONFIG_CMDLINE_FORCE=y' or s == 'CONFIG_CMDLINE_EXTEND=y' for s in config)
assert 'CONFIG_CMDLINE_FROM_BOOTLOADER=y' in config
with tempfile.TemporaryDirectory() as tmp:
    binary = str(Path(tmp) / 'test')
    subprocess.run(shlex.split(os.environ.get('HOSTCC', 'cc')) + ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-sign-compare', '-DCONFIG_CMDLINE=' + line.split('=', 1)[1], str(root / 'ci/test-recovery-bootargs.c'), '-lfdt', '-o', binary], check=True)
    subprocess.run([binary], check=True)
print('PASS final CONFIG_CMDLINE policy reaches actual merged embedded /chosen/bootargs')
