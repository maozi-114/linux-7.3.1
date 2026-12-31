#!/usr/bin/env bash
set -euo pipefail
cd "${GITHUB_WORKSPACE:-$(pwd)}"
ROOT="$PWD"
EXPECTED=ff20a6e8e612fbf82a185e7a8ceec9413e6d978ce0f1a0835cd25713cd0e2d3e
mkdir -p out dsh-out
export CCACHE_DIR="$ROOT/.ccache" CCACHE_BASEDIR="$ROOT"
ccache --set-config=compiler_check=content
ccache --max-size=2G
ccache --zero-stats
check_config() {
  echo "$EXPECTED  ci/configs/gpu-fixed.config" | sha256sum -c -
  echo "$EXPECTED  out/.config" | sha256sum -c -
  cmp ci/configs/gpu-fixed.config out/.config
}
finish() {
  result=$?
  trap - EXIT
  if ! check_config > dsh-out/config-final-check.txt 2>&1; then result=90; fi
  cp out/.config dsh-out/kernel.config
  sha256sum out/.config > dsh-out/config-after.sha256
  ccache --show-stats > dsh-out/ccache-after.txt
  ccache --print-stats > dsh-out/ccache-stats.txt
  echo "$result" > dsh-out/exit-code.txt
  exit "$result"
}
cp ci/configs/gpu-fixed.config out/.config
trap finish EXIT
check_config > dsh-out/config-before-check.txt
rg -x '# CONFIG_MODULES is not set' out/.config
sha256sum out/.config > dsh-out/config-before.sha256
ccache --show-stats > dsh-out/ccache-before.txt
export KCONFIG_NOSILENTUPDATE=1
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 prepare > dsh-out/prepare.log 2>&1
check_config > dsh-out/config-prepare-check.txt
for f in include/generated/autoconf.h include/config/auto.conf include/generated/utsrelease.h include/generated/asm-offsets.h arch/arm64/include/generated/uapi/asm/unistd_64.h scripts/basic/fixdep; do
 test -s "out/$f" || { echo "Missing prepared header/tool: out/$f"; exit 2; }
done
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/" > dsh-out/target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/ > dsh-out/gpu-build.log 2>&1
check_config > dsh-out/config-build-check.txt
test -s out/drivers/gpu/pvr/pvrsrvkm.o
test -s out/drivers/gpu/pvr/built-in.a
llvm-readelf -h out/drivers/gpu/pvr/pvrsrvkm.o > dsh-out/elf-header.txt
sha256sum out/drivers/gpu/pvr/pvrsrvkm.o out/drivers/gpu/pvr/built-in.a > dsh-out/gpu-objects.sha256
cp out/drivers/gpu/pvr/pvrsrvkm.o out/drivers/gpu/pvr/built-in.a dsh-out/
