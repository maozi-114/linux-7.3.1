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
if test -f out/.watch-config.sha256; then
 sha256sum -c out/.watch-config.sha256
else
 case $(sha256sum out/.config | cut -d' ' -f1) in
  0b7ce5d1f2713580f8e136fb738014426a0b813ae1299ef77dc74ce40f569f87|7f585c23514bccf06aba5d53fbc296a054775d6c8f62ecfc4cd4be815f29f3c4) ;;
  *) echo 'Unknown seed config' >&2; exit 1 ;;
 esac
fi
grep -qx CONFIG_AIO=y out/.config
cp out/.config dsh-out/restored.config
dtc -I dts -O dtb -i board -o board/uws6152-recovery.dtb board/uws6152-recovery.dts > dsh-out/dtc.log 2>&1
scripts/kconfig/merge_config.sh -m -O out out/.config board/android-watch.config > dsh-out/merge.log
build() { make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 "$@"; }
build olddefconfig > dsh-out/configure.log 2>&1 || { cat dsh-out/configure.log; exit 1; }
scripts/diffconfig dsh-out/restored.config out/.config > dsh-out/config.diff
cp out/.config dsh-out/android.config
while read -r opt; do
 case "$opt" in CONFIG_*=y) grep -Fxq "$opt" out/.config || echo "$opt" >> dsh-out/unresolved.txt;; esac
done < board/android-watch.config
test ! -s dsh-out/unresolved.txt || { cat dsh-out/unresolved.txt; exit 1; }
for opt in CROSS_MEMORY_ATTACH ANDROID_BINDERFS ANDROID_BINDER_IPC USERFAULTFD HIGH_RES_TIMERS PM PM_WAKELOCKS USB_MUSB_SHARKL5 USB_SHARKL5_PHY USB_MUSB_GADGET SPRD_ION_COMPAT COMPAT_32BIT_TIME USB_CONFIGFS_F_FS NET_KEY AIO MODVERSIONS; do
 grep -Fx "CONFIG_$opt=y" out/.config
done
grep -Fx 'CONFIG_ARM64_RECOVERY_DTB_PATH="board/uws6152-recovery.dtb"' out/.config
grep -Fx 'SUBLEVEL = 1' Makefile
# Reuse the ACK build output and rebuild the updated config incrementally.
build drivers/gpu/drm/sprd/sprd_dpu.o > dsh-out/objects.log 2>&1 || { tail -n 100 dsh-out/objects.log; exit 1; }
build Image > dsh-out/build.log 2>&1 || { tail -n 100 dsh-out/build.log; exit 1; }
build drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/gpu.log 2>&1 || { tail -n 100 dsh-out/gpu.log; exit 1; }
cmp dsh-out/android.config out/.config
sha256sum out/.config > out/.watch-config.sha256
cp out/Module.symvers dsh-out/Module.symvers
llvm-nm out/vmlinux > dsh-out/kernel-symbols.txt
grep ' T __arm64_sys_process_vm_readv$' dsh-out/kernel-symbols.txt
llvm-nm -u out/vmlinux > dsh-out/vmlinux-undefined.txt
test ! -s dsh-out/vmlinux-undefined.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
grep 'vermagic=.*modversions' dsh-out/modinfo.txt
cp out/arch/arm64/boot/Image dsh-out/Image
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/.config dsh-out/kernel.config
cp board/uws6152-recovery.dtb dsh-out/board.dtb
(cd dsh-out && sha256sum Image pvrsrvkm.ko Module.symvers kernel.config board.dtb > SHA256SUMS)
if [[ ${BUILD_MODEM:-false} == true ]]; then
 make -j4 O=out ARCH=arm64 LLVM=1 CC='ccache clang' M="$PWD/android/modem" modules 2>&1 | tee dsh-out/modem.log
 cp android/modem/sprd_*73.ko dsh-out/
 cp android/modem/Module.symvers dsh-out/modem.symvers
 (cd dsh-out && sha256sum sprd_*73.ko >> SHA256SUMS)
fi
