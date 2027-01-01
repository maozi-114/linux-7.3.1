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
test -s out/vmlinux.o
test -s out/Module.symvers
echo '735540d94bddc1e9d0e5849539bb520448d374a2f8aba0ef718a7402ae62fea4  out/.config' | sha256sum -c -
cp out/.config dsh-out/restored.config
scripts/config --file out/.config -e NET_KEY
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' olddefconfig
grep -Fx 'CONFIG_NET_KEY=y' out/.config
cp out/.config dsh-out/net-key.config
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 net/key/af_key.o > dsh-out/objects.log 2>&1 || { tail -n 80 dsh-out/objects.log; exit 1; }
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image > dsh-out/build.log 2>&1 || { tail -n 80 dsh-out/build.log; exit 1; }
cmp out/.config dsh-out/net-key.config
llvm-nm out/vmlinux > dsh-out/kernel-symbols.txt
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/Module.symvers dsh-out/Module.symvers
cp board/uws6152-recovery.dtb dsh-out/board.dtb
cp out/.config dsh-out/kernel.config
(cd dsh-out && sha256sum Image pvrsrvkm.ko Module.symvers kernel.config board.dtb > SHA256SUMS)
