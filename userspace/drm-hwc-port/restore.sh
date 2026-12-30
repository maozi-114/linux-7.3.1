#!/system/bin/sh
# Run as root only after a deployment using the documented exact paths.
# No reboot or service restart is performed.
set -eu
B=/data/local/tmp/drm-hwc-backup
V=/vendor/etc/init/android.hardware.graphics.composer@2.1-service.rc
cat "$B/complete" >/dev/null
cp "$B/composer.rc" "$V"
# The original hwcomposer.ums312.so was never modified.
rm -f /vendor/bin/hw/drm-hwc-selector.sh
rm -f /vendor/lib64/libdrm_hwc_select.so
rm -f /vendor/lib64/hw/hwcomposer.drm_img.so
# manifest and build.prop were not edited; saved copies are available for review.
