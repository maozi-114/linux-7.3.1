#!/usr/bin/env bash
set -euo pipefail
ROOT="${GITHUB_WORKSPACE:-$(pwd)}"
SRC="$ROOT"
OUT="$ROOT/out"
ART="$ROOT/dsh-out"
PROFILE="${KERNEL_PROFILE:-generic}"
export CCACHE_DIR="${CCACHE_DIR:-$HOME/.cache/ccache}"
export CCACHE_BASEDIR="$ROOT"
export KBUILD_BUILD_USER=builder KBUILD_BUILD_HOST=github
export KBUILD_BUILD_TIMESTAMP='2026-01-01 00:00:00 UTC'
export KBUILD_BUILD_VERSION=1
mkdir -p "$ART" "$CCACHE_DIR" "$OUT"
command -v ccache >/dev/null
ccache --max-size=2G
ccache --set-config=compiler_check=content
test -f "$SRC/Makefile"
git -C "$SRC" rev-parse HEAD | tee "$ART/source-commit.txt"
printf '%s\n' "$PROFILE" > "$ART/profile.txt"
case "$PROFILE" in
  generic)
    make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 defconfig
    if [ -n "${KERNEL_CONFIG:-}" ]; then
      test -f "$SRC/$KERNEL_CONFIG"
      cp "$SRC/$KERNEL_CONFIG" "$OUT/.config"
    fi
    ;;
  recovery)
    # Generate the embedded blob on the runner; no local binary is committed.
    dtc -I dts -O dtb -i "$SRC/board" \
      -o "$SRC/board/uws6152-recovery.dtb" "$SRC/board/uws6152-recovery.dts"
    cp "$SRC/board/uws6152-recovery.dtb" "$ART/uws6152-recovery.dtb"
    KCONFIG_ALLCONFIG=/dev/null make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 allnoconfig
    "$SRC/scripts/kconfig/merge_config.sh" -m -O "$OUT" "$OUT/.config" \
      "$SRC/ci/configs/recovery-diagnostic.config" \
      "$SRC/ci/configs/minimal-recovery.config" \
      "$SRC/ci/configs/recovery-integration.config" \
      "$SRC/ci/configs/recovery-emmc-ro.config" \
      "$SRC/ci/configs/recovery-init.config" \
      "$SRC/ci/configs/recovery-display.config" \
      "$SRC/ci/configs/recovery-touch.config" \
      "$SRC/ci/configs/recovery-keys.config" \
      "$SRC/ci/configs/android-boot-test.config"
    ;;
  *) echo "Unknown KERNEL_PROFILE: $PROFILE" >&2; exit 2 ;;
esac
if [ -n "${KERNEL_CONFIG_FRAGMENT:-}" ]; then
  test -f "$SRC/$KERNEL_CONFIG_FRAGMENT"
  "$SRC/scripts/kconfig/merge_config.sh" -m -O "$OUT" \
    "$OUT/.config" "$SRC/$KERNEL_CONFIG_FRAGMENT"
fi
make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 olddefconfig
cp "$OUT/.config" "$ART/kernel.config"
if [ "$PROFILE" = recovery ]; then
  python3 "$SRC/ci/verify-recovery.py" "$OUT/.config"
fi
clang --version > "$ART/compiler.txt"
run_build() {
  local label=$1 started=$SECONDS
  ccache --zero-stats
  make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 \
    CC='ccache clang' -j"$(nproc)" Image
  printf '%s_seconds=%s\n' "$label" "$((SECONDS-started))" | tee -a "$ART/timing.txt"
  ccache --show-stats | tee "$ART/ccache-$label.txt"
}
if [ "${BENCHMARK:-false}" = true ]; then
  export CCACHE_DIR="$ROOT/benchmark-ccache"
  mkdir -p "$CCACHE_DIR"
  ccache --max-size=2G
  ccache --set-config=compiler_check=content
  run_build cold
  make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 clean
  run_build warm
else
  run_build build
fi
cp "$OUT/arch/arm64/boot/Image" "$ART/Image"
if [ "$PROFILE" = recovery ]; then
  llvm-nm -n "$OUT/vmlinux" > "$ART/vmlinux.nm"
  python3 "$SRC/ci/verify-recovery.py" "$OUT/.config" "$ART"
fi
(cd "$ART" && sha256sum Image kernel.config source-commit.txt > SHA256SUMS
 if [ -f uws6152-recovery.dtb ]; then sha256sum uws6152-recovery.dtb >> SHA256SUMS; fi)
