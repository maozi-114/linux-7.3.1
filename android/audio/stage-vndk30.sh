#!/bin/sh
# Prepare an overlay for the existing VNDK30 audio service. No device writes.
set -eu
here=$(dirname "$(realpath "$0")")
artifact=$(realpath "$1")
dest=$2
mkdir "$dest"
mkdir -p "$dest/vendor/lib/hw" "$dest/vendor/etc/seccomp_policy"
install -m 0644 "$here/mediaextractor.policy" "$dest/vendor/etc/seccomp_policy/mediaextractor.policy"
# libhardware checks ro.hardware before ro.board.platform (ums312). Keep
# the original module available to recovery and other board variants.
so="$artifact/arm/audio.primary.uws6152.so"
readelf -h "$so" | grep -q 'Class:.*ELF32'
readelf -h "$so" | grep -q 'Machine:.*ARM'
readelf --dyn-syms -W "$so" | grep -q 'GLOBAL.*DEFAULT.* HMI$'
install -m 0644 "$so" "$dest/vendor/lib/hw/audio.primary.uws6152_1h10_go.so"
# Preserve all other includes in the device's active audio_policy_configuration.
sed -n '/<module name="primary"/,/<\/module>/p' "$here/audio_policy_configuration.xml" > "$dest/vendor/etc/primary_audio_policy_configuration.xml"
cd "$dest"
sha256sum vendor/lib/hw/*.so vendor/etc/*.xml vendor/etc/seccomp_policy/mediaextractor.policy
