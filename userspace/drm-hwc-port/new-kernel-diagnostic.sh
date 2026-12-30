#!/system/bin/sh
# Run as root after a manual 7.3 boot. Never stops HWC or requests DRM master.
set -eu
case "$(uname -r)" in 7.3*) ;; *) echo 'REFUSE: requires 7.3 kernel'; exit 2;; esac
D=/data/local/tmp/drm-hwc-diagnostic
export LD_LIBRARY_PATH=/apex/com.android.vndk.v28/lib64:/vendor/lib64:/system/lib64
"$D/drm_diag" /dev/dri/card0
"$D/allocator_probe-final" --prime-7.3
# HAL open is a separate operation requiring current HWC to be absent and an
# explicitly controlled test session. This script deliberately does not do it.
