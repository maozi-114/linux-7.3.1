#!/vendor/bin/sh
# Candidate only. The original HWC module is never overwritten.
set -eu
case "$(uname -r)" in
  4.14.*) exec /vendor/bin/hw/android.hardware.graphics.composer@2.1-service ;;
  7.3*)
    # Explicit per-boot opt in; default boots retain the original service.
    if [ "$(getprop vendor.hwc.drm.test)" = 1 ]; then
      test -f /vendor/lib64/hw/hwcomposer.drm_img.so
      export DRM_HWC_TEST_PROCESS=1
      export IMG_DRM_ABI=ums312-148
      export LD_PRELOAD=/vendor/lib64/libdrm_hwc_select.so
      exec /vendor/bin/hw/android.hardware.graphics.composer@2.1-service
    fi
    exec /vendor/bin/hw/android.hardware.graphics.composer@2.1-service ;;
  *) exec /vendor/bin/hw/android.hardware.graphics.composer@2.1-service ;;
esac
