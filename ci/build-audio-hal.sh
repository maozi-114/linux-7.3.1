#!/usr/bin/env bash
set -euo pipefail
cd "$GITHUB_WORKSPACE"
audio_deps="$PWD/audio-deps"
audio_out="$PWD/audio-out"
mkdir -p "$audio_deps/headers" "$audio_deps/tinyalsa" "$audio_out"
trap 'audio_result=$?; printf "%s\n" "$audio_result" > "$audio_out/exit-code.txt"' EXIT
audio_vndk_commit=5f9884aa352825291757dfd6694b874ad8c1805e
audio_tinyalsa_commit=870e9b969b117ade5d43ebb8b15b30bc84ce158e
fetch_archive() {
    local url=$1 output=$2
    curl --fail --location --retry 3 --connect-timeout 20 --max-time 300 "$url" -o "$output"
}
if [[ ! -f "$audio_deps/headers/hardware/libhardware/include/hardware/audio.h" ]]; then
    fetch_archive "https://android.googlesource.com/platform/prebuilts/vndk/v30/+archive/$audio_vndk_commit/arm/include.tar.gz" "$audio_deps/vndk-headers.tar.gz"
    tar -xzf "$audio_deps/vndk-headers.tar.gz" -C "$audio_deps/headers"
fi
if [[ ! -f "$audio_deps/tinyalsa/pcm.c" ]]; then
    fetch_archive "https://android.googlesource.com/platform/external/tinyalsa/+archive/$audio_tinyalsa_commit.tar.gz" "$audio_deps/tinyalsa.tar.gz"
    tar -xzf "$audio_deps/tinyalsa.tar.gz" -C "$audio_deps/tinyalsa"
fi
audio_ndk_root="$(find /usr/local/lib/android/sdk/ndk -mindepth 1 -maxdepth 1 -type d | sort -V | tail -n 1)"
test -n "$audio_ndk_root"
audio_bin="$audio_ndk_root/toolchains/llvm/prebuilt/linux-x86_64/bin"
audio_flags=(-std=gnu11 -O2 -g -fPIC -fvisibility=hidden -I"$audio_deps/tinyalsa/include")
while IFS= read -r -d '' audio_include; do
    audio_flags+=(-I"$audio_include")
done < <(find "$audio_deps/headers" -type d -name include -print0)

for audio_arch in arm arm64; do
    case "$audio_arch" in
        arm) audio_target=armv7a-linux-androideabi30 ;;
        arm64) audio_target=aarch64-linux-android30 ;;
    esac
    mkdir -p "$audio_out/$audio_arch"
    audio_cc="$audio_bin/$audio_target-clang"
    "$audio_cc" --version > "$audio_out/$audio_arch/compiler.txt"
    "$audio_cc" "${audio_flags[@]}" -Wall -Wextra -Werror -Wno-unused-parameter \
        -c android/audio/legacy-primary.c -o "$audio_out/$audio_arch/primary.o"
    "$audio_cc" "${audio_flags[@]}" -c "$audio_deps/tinyalsa/pcm.c" \
        -o "$audio_out/$audio_arch/pcm.o"
    "$audio_cc" -shared "$audio_out/$audio_arch/primary.o" "$audio_out/$audio_arch/pcm.o" \
        -Wl,--no-undefined,-z,relro,-z,now,-soname,audio.primary.uws6152.so \
        -llog -ldl -lm -o "$audio_out/$audio_arch/audio.primary.uws6152.so"
    "$audio_bin/llvm-readelf" -h -d -s "$audio_out/$audio_arch/audio.primary.uws6152.so" \
        > "$audio_out/$audio_arch/elf.txt"
    "$audio_bin/llvm-nm" -D --defined-only "$audio_out/$audio_arch/audio.primary.uws6152.so" \
        > "$audio_out/$audio_arch/exports.txt"
    grep -E ' [BD] HMI$' "$audio_out/$audio_arch/exports.txt"
    "$audio_cc" -std=gnu11 -O2 -Wall -Wextra -Werror android/audio/alsa-probe.c \
        -o "$audio_out/$audio_arch/uws6152-alsa-probe"
    "$audio_cc" "${audio_flags[@]}" -Wall -Wextra -Werror android/audio/hal-probe.c \
        -ldl -o "$audio_out/$audio_arch/uws6152-hal-probe"
done
printf 'vndk_headers=%s\ntinyalsa=%s\n' "$audio_vndk_commit" "$audio_tinyalsa_commit" \
    > "$audio_out/sources.txt"
cp "$audio_deps/tinyalsa/NOTICE" "$audio_out/tinyalsa-NOTICE"
(cd "$audio_out" && sha256sum arm/audio.primary.uws6152.so arm64/audio.primary.uws6152.so \
    arm/uws6152-alsa-probe arm64/uws6152-alsa-probe \
    arm/uws6152-hal-probe arm64/uws6152-hal-probe > SHA256SUMS)
