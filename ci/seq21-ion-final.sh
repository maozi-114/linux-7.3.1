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
echo '3f798e28d98cbe7156ca95263abe12aa656b782840737626bd9ba618ce000535  out/.config' | sha256sum -c -
grep -qx CONFIG_AIO=y out/.config
cp out/.config dsh-out/restored.config
cp out/Module.symvers dsh-out/Module.symvers
cp out/modules.order dsh-out/modules.order
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
sha256sum out/arch/arm64/boot/Image out/vmlinux > dsh-out/kernel-before.sha256
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/build.log 2>&1 || { tail -n 80 dsh-out/build.log; exit 1; }
sha256sum -c dsh-out/kernel-before.sha256
cmp dsh-out/restored.config out/.config
cp dsh-out/Module.symvers out/Module.symvers
cp dsh-out/modules.order out/modules.order
llvm-nm out/vmlinux > dsh-out/kernel-symbols.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/.config dsh-out/kernel.config
cp board/uws6152-recovery.dtb dsh-out/board.dtb
(cd dsh-out && sha256sum Image pvrsrvkm.ko Module.symvers kernel.config board.dtb > SHA256SUMS)
