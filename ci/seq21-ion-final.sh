#!/usr/bin/env bash
set -euo pipefail
cd "$GITHUB_WORKSPACE"
mkdir -p dsh-out
export CCACHE_DIR="$PWD/.ccache" CCACHE_BASEDIR="$PWD"
ccache --set-config=compiler_check=content
ccache --max-size=2G
ccache --show-stats > dsh-out/ccache-before.txt
finish() {
 result=$?; trap - EXIT
 cp out/.config dsh-out/kernel.config
 ccache --show-stats > dsh-out/ccache-after.txt
 ccache --print-stats > dsh-out/ccache-stats.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
trap finish EXIT
test -s out/.config
test -s out/vmlinux
test -s out/Module.symvers
echo 'f880a5a4866e998edeb7e6848c0fc52aa83b06898a4ad82a4876cc630840f577  out/.config' | sha256sum -c -
cp out/.config dsh-out/restored.config
scripts/kconfig/merge_config.sh -m -O out out/.config ci/uws6152-usb-compat.config > dsh-out/merge-config.log
python3 - <<'PY'
from pathlib import Path
p=Path('out/.config');s=p.read_text();lines=s.splitlines(True)
assert any(l.startswith('CONFIG_CMDLINE=') and 'keep_bootcon' in l for l in lines)
p.write_text(''.join(l.replace('keep_bootcon ', '').replace(' keep_bootcon', '') if l.startswith('CONFIG_CMDLINE=') else l for l in lines))
PY
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' olddefconfig > dsh-out/configure.log 2>&1
python3 - <<'PY'
from pathlib import Path
import re,difflib
before=Path('dsh-out/restored.config').read_text();after=Path('out/.config').read_text()
Path('dsh-out/config-delta.diff').write_text(''.join(difflib.unified_diff(before.splitlines(True),after.splitlines(True))))
def config(text):
 result={}
 for l in text.splitlines():
  if l.startswith('CONFIG_'): k,v=l.split('=',1);result[k]=v
  elif l.startswith('# CONFIG_') and l.endswith(' is not set'):result[l[2:-11]]='n'
 return result
b=config(before);a=config(after);request=config(Path('ci/uws6152-usb-compat.config').read_text())
for k,v in request.items():assert a.get(k)==v,(k,a.get(k),v)
assert a.get('CONFIG_PM','n')=='n'
assert a['CONFIG_MODULES']=='y' and a['CONFIG_SPRD_ION_COMPAT']=='y'
assert 'keep_bootcon' not in a['CONFIG_CMDLINE']
assert 'ignore_loglevel' in a['CONFIG_CMDLINE']
# Kconfig may enable required dependencies. Preserve all existing enabled
# features and numeric/string settings; record the full diff for dependency review.
for k,v in b.items():
 if k not in request and k!='CONFIG_CMDLINE' and v!='n':
  assert a.get(k)==v,(k,v,a.get(k))
PY
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image modules" > dsh-out/build-target.txt
# This candidate needs a new embedded DT, USB built-ins and time32 handlers.
# Reuse all restored output/ccache; perform the necessary final link once.
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image modules > dsh-out/build.log 2>&1 || { tail -n 100 dsh-out/build.log; exit 1; }
test -s out/arch/arm64/boot/Image
test -s out/drivers/gpu/pvr/pvrsrvkm.ko
llvm-nm out/vmlinux > dsh-out/kernel-symbols.txt
for symbol in __arm64_sys_clock_gettime32 __arm64_sys_futex_time32; do rg -q " $symbol$" dsh-out/kernel-symbols.txt; done
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/Module.symvers dsh-out/Module.symvers
cp out/.config dsh-out/kernel.config
cp board/uws6152-recovery.dtb dsh-out/board.dtb
(cd dsh-out && sha256sum Image pvrsrvkm.ko Module.symvers kernel.config board.dtb > SHA256SUMS)
