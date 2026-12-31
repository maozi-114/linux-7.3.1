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
 if ! cmp -s dsh-out/restored.config out/.config; then
  diff -u dsh-out/restored.config out/.config > dsh-out/config-delta.diff || true
  result=1
 fi
 # Single-module modpost replaces the global symbol/order files. Keep the
 # validated full-build versions in the reusable output cache.
 if test -s dsh-out/Module.symvers; then cp dsh-out/Module.symvers out/Module.symvers; fi
 if test -f dsh-out/modules.order; then cp dsh-out/modules.order out/modules.order; fi
 ccache --show-stats > dsh-out/ccache-after.txt
 ccache --print-stats > dsh-out/ccache-stats.txt
 echo "$result" > dsh-out/exit-code.txt
 exit "$result"
}
test -s out/.config
test -s out/vmlinux
test -s out/vmlinux.o
test -s out/Module.symvers
test -s out/include/generated/autoconf.h
echo 'f880a5a4866e998edeb7e6848c0fc52aa83b06898a4ad82a4876cc630840f577  out/.config' | sha256sum -c -
grep -qx 'CONFIG_MODULES=y' out/.config
grep -qx 'CONFIG_MODULE_UNLOAD=y' out/.config
cp out/.config dsh-out/restored.config
cp out/Module.symvers dsh-out/Module.symvers
if test -f out/modules.order; then cp out/modules.order dsh-out/modules.order; fi
trap finish EXIT
sha256sum out/arch/arm64/boot/Image out/vmlinux > dsh-out/kernel-before.sha256
printf '%s\n' "make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/pvrsrvkm.ko" > dsh-out/build-target.txt
make O=out ARCH=arm64 LLVM=1 CC='ccache clang' -j4 drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/build.log 2>&1 || { tail -n 100 dsh-out/build.log; exit 1; }
sha256sum -c dsh-out/kernel-before.sha256
cmp dsh-out/restored.config out/.config
test -s out/drivers/gpu/pvr/pvrsrvkm.ko
llvm-nm out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/gpu-symbols.txt
rg -q ' T WorkEstPrepare' dsh-out/gpu-symbols.txt
llvm-readelf -p .modinfo out/drivers/gpu/pvr/pvrsrvkm.ko > dsh-out/modinfo.txt
rg -q 'vermagic=7\.3\.1-logpersist-v1\+ SMP preempt mod_unload aarch64' dsh-out/modinfo.txt
rg -q 'import_ns=DMA_BUF' dsh-out/modinfo.txt
python3 - <<'PY'
import pathlib, subprocess
symbols = {line.split()[1] for line in pathlib.Path('dsh-out/Module.symvers').read_text().splitlines()}
undefined = subprocess.check_output(['llvm-nm', '-u', 'out/drivers/gpu/pvr/pvrsrvkm.ko'], text=True)
missing = sorted({line.split()[-1] for line in undefined.splitlines()} - symbols)
pathlib.Path('dsh-out/undefined-check.txt').write_text(f'Missing exports: {missing}\n')
assert not missing, missing
PY
cp out/drivers/gpu/pvr/pvrsrvkm.ko dsh-out/pvrsrvkm.ko
cp out/.config dsh-out/kernel.config
(cd dsh-out && sha256sum pvrsrvkm.ko kernel.config Module.symvers > SHA256SUMS)
cat dsh-out/undefined-check.txt dsh-out/modinfo.txt
