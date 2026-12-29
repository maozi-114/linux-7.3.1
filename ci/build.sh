#!/usr/bin/env bash
set -euo pipefail
ROOT="${GITHUB_WORKSPACE:-$(pwd)}"
SRC="$ROOT"
OUT="$ROOT/out"
ART="$ROOT/dsh-out"
export CCACHE_DIR="${CCACHE_DIR:-$HOME/.cache/ccache}"
export CCACHE_BASEDIR="$ROOT"
export KBUILD_BUILD_USER=builder KBUILD_BUILD_HOST=github
export KBUILD_BUILD_TIMESTAMP='2026-01-01 00:00:00 UTC'
export KBUILD_BUILD_VERSION=1
mkdir -p "$ART" "$CCACHE_DIR"
command -v ccache >/dev/null
ccache --max-size=2G
ccache --set-config=compiler_check=content
# Source is checked out by the workflow. Keep all edits in its Git history.
test -f "$SRC/Makefile"
git -C "$SRC" rev-parse HEAD | tee "$ART/source-commit.txt"
make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 defconfig
if [ -n "${KERNEL_CONFIG:-}" ]; then
  test -f "$SRC/$KERNEL_CONFIG"
  cp "$SRC/$KERNEL_CONFIG" "$OUT/.config"
fi
make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 olddefconfig
cp "$OUT/.config" "$ART/kernel.config"
clang --version > "$ART/compiler.txt"
run_build() {
  local label=$1 started=$SECONDS
  ccache --zero-stats
  make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 \
    CC='ccache clang' -j"$(nproc)" Image
  printf '%s_seconds=%s\n' "$label" "$((SECONDS-started))" | tee -a "$ART/timing.txt"
  ccache --show-stats | tee "$ART/ccache-$label.txt"
}
# Benchmark uses an isolated cache; it does not erase the restored CI cache.
if [ "${BENCHMARK:-false}" = true ]; then
  export CCACHE_DIR="$ROOT/benchmark-ccache"
  mkdir -p "$CCACHE_DIR"
  ccache --max-size=2G
  ccache --set-config=compiler_check=content
  run_build cold
  # Remove objects while preserving config, forcing make to invoke the compiler.
  make -C "$SRC" O="$OUT" ARCH=arm64 LLVM=1 clean
  run_build warm
else
  run_build build
fi
cp "$OUT/arch/arm64/boot/Image" "$ART/Image"
(cd "$ART" && sha256sum Image > SHA256SUMS)
