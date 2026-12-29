#!/sbin/sh
# Future NEW 7.3 recovery only; run manually after reviewing early MMC logs.
# No automatic invocation by init or rec-logd. Never writes a raw block device.
set -eu
case "$(uname -r)" in 7.3*) ;; *) echo 'REFUSE: requires new 7.3 recovery'; exit 1;; esac
case "${1:-}" in
  --identity)
    exec /sbin/rec-logd --check
    ;;
  --write-verify)
    echo 'Review /dev/rec-log-ram/status.txt and /rec-logs/boot-*/initial-dmesg.txt first.'
    echo 'A PASS verifies one synchronous 4096-byte regular file, not power-loss durability.'
    exec /sbin/rec-logd --write-verify
    ;;
  *)
    echo 'Usage: /sbin/rec-log-check.sh --identity | --write-verify'
    exit 2
    ;;
esac
