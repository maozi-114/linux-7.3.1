#!/usr/bin/env bash
set -euo pipefail
cd "$GITHUB_WORKSPACE"
mkdir -p dsh-out
export CCACHE_DIR="$PWD/.ccache" CCACHE_BASEDIR="$PWD"
ccache --set-config=compiler_check=content
ccache --show-stats > dsh-out/ccache-before.txt
finish() {
 result=$?; trap - EXIT
 cp out/.config dsh-out/kernel.config
 ccache --show-stats > dsh-out/ccache-after.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
trap finish EXIT
test -s out/vmlinux
test -s out/vmlinux.o
test -s out/Module.symvers
echo 'ad0e2c9904a859759d210cac4d60f9936e03a4d6cae2831699e00db9f15e56ce  out/.config' | sha256sum -c -
cp out/.config dsh-out/restored.config
scripts/config --file out/.config --enable AIO
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' olddefconfig > dsh-out/configure.log 2>&1
sed '/^CONFIG_AIO=y$/d; /^# CONFIG_AIO is not set$/d' dsh-out/restored.config > dsh-out/config-before-filtered
sed '/^CONFIG_AIO=y$/d; /^# CONFIG_AIO is not set$/d' out/.config > dsh-out/config-after-filtered
cmp dsh-out/config-before-filtered dsh-out/config-after-filtered
grep -qx CONFIG_AIO=y out/.config
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 fs/aio.o > dsh-out/aio-object.log 2>&1 || { tail -n 80 dsh-out/aio-object.log; exit 1; }
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image" > dsh-out/build-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image > dsh-out/build.log 2>&1 || { tail -n 80 dsh-out/build.log; exit 1; }
grep -qx CONFIG_AIO=y out/.config
llvm-nm out/vmlinux > dsh-out/kernel-symbols.txt
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/Module.symvers dsh-out/Module.symvers
cp out/.config dsh-out/kernel.config
cp board/uws6152-recovery.dtb dsh-out/board.dtb
(cd dsh-out && sha256sum Image pvrsrvkm.ko Module.symvers kernel.config board.dtb > SHA256SUMS)
