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
test -s out/.config
test -s out/vmlinux
test -s out/include/generated/autoconf.h
cp out/.config dsh-out/restored.config
scripts/config --file out/.config -e MODULES -e MODULE_UNLOAD
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' olddefconfig > dsh-out/configure.log 2>&1
diff -u dsh-out/restored.config out/.config > dsh-out/config-delta.diff || test "$?" = 1
sha256sum out/.config > dsh-out/config-after.sha256
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image modules" > dsh-out/build-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image modules > dsh-out/build.log 2>&1
test -s out/arch/arm64/boot/Image
test -s out/drivers/gpu/pvr/pvrsrvkm.ko
test -s out/Module.symvers
llvm-nm out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/gpu-symbols.txt
rg -q ' T WorkEstPrepare' dsh-out/gpu-symbols.txt
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-nm -n out/vmlinux > dsh-out/vmlinux.nm
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/Module.symvers dsh-out/Module.symvers
cp out/.config dsh-out/kernel.config
(cd dsh-out && sha256sum Image pvrsrvkm.ko kernel.config Module.symvers > SHA256SUMS)
