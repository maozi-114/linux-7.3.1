#!/vendor/bin/sh
# 4.14 and unknown kernels always execute the original Composer 2.1 service.
set -eu
case "$(uname -r)" in
  7.3|7.3.*|7.3-*|7.3+*)
    export IMG_DRM_ABI=ums312-113-160-static
    export DRM_HWC_TEST_PROCESS=1
    export LD_PRELOAD=/vendor/lib64/libdrm_hwc_select.so
    ;;
esac
exec /vendor/bin/hw/android.hardware.graphics.composer@2.1-service
