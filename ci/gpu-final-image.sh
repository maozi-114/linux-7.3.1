#!/usr/bin/env bash
set -euo pipefail
cd "$GITHUB_WORKSPACE"
EXPECTED=215b6776fac63cd07f614095d1e501ad983324ed22a0a9c2940938e09d2ad39c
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
 (cd dsh-out && sha256sum kernel.config > kernel.config.sha256)
 ccache --show-stats > dsh-out/ccache-after.txt
 ccache --print-stats > dsh-out/ccache-stats.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
trap finish EXIT
sha256sum out/.config > dsh-out/restored-config.sha256
# Only authorized delta is REGULATOR_SC2730=y, preserve every other config byte.
cp out/.config dsh-out/restored.config
cmp out/.config ci/configs/gpu-fixed.config
diff -u dsh-out/restored.config out/.config > dsh-out/config-delta.diff || test "$?" -eq 1
check > dsh-out/config-before-check.txt
ccache --show-stats > dsh-out/ccache-before.txt
test -s out/drivers/gpu/pvr/built-in.a
llvm-ar t out/drivers/gpu/pvr/built-in.a > dsh-out/restored-gpu-members.txt
test "$(wc -l < dsh-out/restored-gpu-members.txt)" -eq 128
while read -r obj; do test -s "$obj"; done < dsh-out/restored-gpu-members.txt
# Require the complete enabled out; never fall back to a fresh full build.
test -s out/vmlinux
test -s out/arch/arm64/boot/Image
test -s out/include/generated/autoconf.h
test -s out/drivers/gpu/pvr/kernel/drivers/staging/imgtec/pvr_drm.o
# Generate the unchanged embedded DT required by the original immutable configuration.
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
sha256sum board/uws6152-recovery.dtb > dsh-out/embedded-dtb.sha256
clang --version > dsh-out/compiler.txt
git rev-parse HEAD > dsh-out/source-commit.txt
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/kernel/drivers/staging/imgtec/pvr_drm.o" > dsh-out/object-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/kernel/drivers/staging/imgtec/pvr_drm.o > dsh-out/pvr_drm-build.log 2>&1
check > dsh-out/config-object-check.txt
cp out/drivers/gpu/pvr/kernel/drivers/staging/imgtec/pvr_drm.o dsh-out/pvr_drm.o
sha256sum dsh-out/pvr_drm.o > dsh-out/pvr_drm.sha256
echo PASS > dsh-out/object-result.txt
ccache --show-stats > dsh-out/ccache-after-object.txt
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image" > dsh-out/target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 Image > dsh-out/image-build.log 2>&1
check > dsh-out/config-build-check.txt
cp out/arch/arm64/boot/Image dsh-out/Image
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
llvm-nm -n out/vmlinux > dsh-out/vmlinux.nm
llvm-nm -u out/drivers/gpu/pvr/built-in.a > dsh-out/gpu-undefined-inputs.txt
cp out/System.map dsh-out/System.map
cp out/.config dsh-out/kernel.config
(cd dsh-out && sha256sum Image kernel.config > SHA256SUMS)
