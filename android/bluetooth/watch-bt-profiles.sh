#!/vendor/bin/sh
# PackageManager parsed the manifest before applying the vendor resource overlay.
set -e
for profile in a2dpsink.A2dpSinkService avrcpcontroller.AvrcpControllerService hfpclient.HeadsetClientService; do
    /system/bin/cmd package enable --user 0 "com.android.bluetooth/.$profile"
done
