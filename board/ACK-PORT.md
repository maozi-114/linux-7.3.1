# Android Common Kernel patch port

The watch keeps Linux 7.3.1 and its existing board drivers.

Source: https://android.googlesource.com/kernel/common
ACK branch: android18-7.3
ACK commit: af63e347589d2845d9db5a2775388cdc966b2a12
Upstream comparison: v7.3.2, df4510aec0063c7f96f5996a165c2261ec099358
Watch base: 7e567fd9d5d6d2e7759125e4e21f944cef4432de
Input binary patch SHA256: c42f873dbddbb0fe31ac80bcf65d167ff421ebe5d2e8431fe1e059edb8c02c1a

The upstream-to-ACK tree difference was applied with Git three-way merging.
The drivers/misc Makefile retains the watch product-log object and adds both
ACK pKVM entries. The x86 VMX conflicts use the ACK pKVM wrappers; x86 is not
built for this arm64 watch. No stable 7.3.1-to-7.3.2 version bump is included.

The existing SharkL5 USB and PHY Kconfig entries no longer require !PM.
Their clock and PHY lifetime code remains unchanged; MUSB uses its existing
PM callbacks. Actual USB suspend/resume remains an on-device validation item.

board/android-watch.config augments the previous watch configuration.
It restores process_vm_readv/writev for ART, enables userfaultfd, binderfs,
high-resolution timers, task/UID accounting, loop devices, PM/wakelocks,
networking and applicable Android compatibility-matrix options. It uses
ANDROID_USB_CONFIGFS_UEVENT, the symbol in this ACK, for gadget notifications.
Legacy ASHMEM and removed instruction-emulation symbols are not fabricated.
CFI and shadow call stack are left at the existing watch settings; they need
a separate audit of the out-of-tree GPU before activation. This is not a
claim that Android VTS or full platform certification has passed.

PVR's ARM64 cache-maintenance loop uses the current privileged uaccess API
when software PAN is enabled. Preemption stays disabled across that loop,
so the TTBR0 state cannot be invalidated by a context switch midway through
the operation.

The CI restores the existing configuration/output/ccache, merges this
fragment, runs olddefconfig, checks the watch-specific options, then builds
the Image and PVR module together. Module version CRCs and vermagic must
match the new Image before deployment. No system/vendor userspace binaries
are changed by this source commit.
