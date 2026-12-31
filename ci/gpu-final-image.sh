#!/usr/bin/env bash
set -euo pipefail
cd "$GITHUB_WORKSPACE"
EXPECTED=ff20a6e8e612fbf82a185e7a8ceec9413e6d978ce0f1a0835cd25713cd0e2d3e
mkdir -p dsh-out
export CCACHE_DIR="$PWD/.ccache" CCACHE_BASEDIR="$PWD" KCONFIG_NOSILENTUPDATE=1
ccache --set-config=compiler_check=content
ccache --max-size=2G
ccache --zero-stats
check() { echo "$EXPECTED  out/.config" | sha256sum -c -; cmp out/.config ci/configs/gpu-fixed.config; }
finish() {
 result=$?; trap - EXIT
 check > dsh-out/config-final-check.txt 2>&1 || result=90
 cp out/.config dsh-out/kernel.config
 ccache --show-stats > dsh-out/ccache-after.txt
 ccache --print-stats > dsh-out/ccache-stats.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
trap finish EXIT
check > dsh-out/config-before-check.txt
ccache --show-stats > dsh-out/ccache-before.txt
test -s out/drivers/gpu/pvr/built-in.a
llvm-ar t out/drivers/gpu/pvr/built-in.a > dsh-out/restored-gpu-members.txt
test "$(wc -l < dsh-out/restored-gpu-members.txt)" -eq 128
while read -r obj; do test -s "$obj"; done < dsh-out/restored-gpu-members.txt
# Recovery cache historically contains ccache, not a full kernel out; only the GPU out is restored.
# Generate the unchanged embedded DT required by the original immutable configuration.
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
sha256sum board/uws6152-recovery.dtb > dsh-out/embedded-dtb.sha256
clang --version > dsh-out/compiler.txt
git rev-parse HEAD > dsh-out/source-commit.txt
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image" > dsh-out/target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image > dsh-out/image-build.log 2>&1
check > dsh-out/config-build-check.txt
cp out/arch/arm64/boot/Image dsh-out/Image
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
llvm-nm -n out/vmlinux > dsh-out/vmlinux.nm
llvm-nm -u out/drivers/gpu/pvr/pvrsrvkm.o > dsh-out/gpu-undefined-inputs.txt
cp out/System.map dsh-out/System.map
(cd dsh-out && sha256sum Image kernel.config > SHA256SUMS)
