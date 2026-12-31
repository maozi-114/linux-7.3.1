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
 (cd dsh-out && sha256sum kernel.config > kernel.config.sha256)
 ccache --show-stats > dsh-out/ccache-after.txt
 ccache --print-stats > dsh-out/ccache-stats.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
trap finish EXIT
echo '215b6776fac63cd07f614095d1e501ad983324ed22a0a9c2940938e09d2ad39c  out/.config' | sha256sum -c -
test -s out/vmlinux
test -s out/arch/arm64/boot/Image
test -s out/drivers/gpu/pvr/built-in.a
test -s out/include/generated/autoconf.h
cp out/.config dsh-out/restored.config
scripts/config --file out/.config -e SPRD_ION_COMPAT
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' olddefconfig > dsh-out/configure.log 2>&1
python3 - <<'PY'
from pathlib import Path
old=Path('dsh-out/restored.config').read_text().splitlines()
new=Path('out/.config').read_text().splitlines()
assert [x for x in new if x!='CONFIG_SPRD_ION_COMPAT=y']==old
assert new.count('CONFIG_SPRD_ION_COMPAT=y')==1
assert Path('out/.config').read_bytes()==Path('ci/configs/gpu-fixed.config').read_bytes()
PY
diff -u dsh-out/restored.config out/.config > dsh-out/config-delta.diff || test "$?" = 1
sha256sum out/.config > dsh-out/config-before.sha256
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/dma-buf/ion_compat.o drivers/gpu/pvr/" > dsh-out/object-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/dma-buf/ion_compat.o drivers/gpu/pvr/ > dsh-out/objects-build.log 2>&1
cp out/drivers/dma-buf/ion_compat.o dsh-out/
llvm-nm out/drivers/gpu/pvr/built-in.a > dsh-out/gpu-symbols.txt
rg -q ' T WorkEstPrepare' dsh-out/gpu-symbols.txt
cp out/.config dsh-out/kernel.config
(cd dsh-out && sha256sum kernel.config ion_compat.o > objects.sha256)
echo PASS > dsh-out/object-result.txt
ccache --show-stats > dsh-out/ccache-after-object.txt
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image" > dsh-out/image-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image > dsh-out/image-build.log 2>&1
cmp out/.config ci/configs/gpu-fixed.config
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/.config dsh-out/kernel.config
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-nm -n out/vmlinux > dsh-out/vmlinux.nm
(cd dsh-out && sha256sum Image kernel.config ion_compat.o > SHA256SUMS)
