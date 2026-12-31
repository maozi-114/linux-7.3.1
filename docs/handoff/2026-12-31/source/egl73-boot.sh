#!/vendor/bin/sh
# post-fs is after the synchronous UM early-fs action. No /data dependency.
case "$(/vendor/bin/uname -r)" in
 7.3|7.3.*|7.3-*|7.3+) ;;
 *) echo 'EGL73_SKIP non-7.3'; exit 0 ;;
esac
umask 077
B=/vendor/bin/egl73-diagnostic
# Cache must be a real mounted filesystem; never write into the rootfs fallback.
n=0
while [ "$n" -lt 15 ]; do
 ready=0
 while read -r dev point fs opts rest; do
  [ "$point" != /cache ] || ready=1
 done < /proc/mounts
 [ "$ready" = 0 ] || break
 n=$((n+1))
 /vendor/bin/sleep 1
done
[ "$ready" = 1 ] || exit 31
read -r boot < /proc/sys/kernel/random/boot_id
case "$boot" in ''|*[!0-9a-f-]*) exit 32 ;; esac
D=/cache/egl73/$boot
mkdir -p /cache/egl73 || exit 33
# Atomic per-boot claim: no automatic retries or repeated EGL attempts.
mkdir "$D" || exit 0
exec > "$D/log" 2>&1
echo "EGL73_BEGIN boot=$boot"
/vendor/bin/date
/vendor/bin/id
/vendor/bin/sha256sum "$B/egl73-launch" "$B/egl73_probe"
# post-fs can precede final APEX/linkerconfig availability on this GSI.
# Wait at most five seconds; refuse rather than use bootstrap namespaces.
n=0
while [ "$n" -lt 5 ]; do
 [ ! -s /linkerconfig/ld.config.txt ] || [ ! -r /apex/com.android.runtime/lib64/bionic/libc.so ] || break
 n=$((n+1))
 /vendor/bin/sleep 1
done
if [ ! -s /linkerconfig/ld.config.txt ] || [ ! -r /apex/com.android.runtime/lib64/bionic/libc.so ]; then
 echo 'EGL73_REFUSE runtime/linkerconfig unavailable'; exit 34
fi
# KILL is bounded even when EGL driver calls hang; parent records the result.
/vendor/bin/timeout -s KILL 40 "$B/egl73-launch"
rc=$?
echo "EGL73_EXIT=$rc"
exit 0
