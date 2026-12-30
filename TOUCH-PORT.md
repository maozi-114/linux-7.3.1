# UWS6152 CST9217 normal touch candidate

Based on authoritative android-work HEAD ed18cefba1b600d23454622803e7da0936779535. Submitted through authenticated GitData with parent/base_tree checks, a fixed path whitelist and force=false; no local historical Git tree is uploaded.

Shipping evidence: CST9217 at 0x5a on I2C3 0x70600000, 400kHz, GIC SPI14 level high; GPIO144 rising edge IRQ, GPIO145 active-low reset; 410x502 coordinates, both axes inverted, no swap. GPIO numbers are controller-relative, not Android global GPIO272/273. Default pinctrl selects EXTINT0/EXTINT1 func4. Real APAPB gate12/AP clock7/ext-26m providers are used; missing clock providers defer/fail rather than silently assuming 26MHz.

The normal-only driver adapts user supplied Hynitron V2.23 core/CST92xx protocol. Firmware loading/upgrading, proc/debug/raw tooling, gestures, ESD updater and arbitrary register interfaces are excluded. Report errors release contacts. Multi-contact records advance by five bytes. Reset uses descriptor logical high to assert physical low, then logical low to release high. SharkL5 table uses the current three-argument pinctrl probe and void remove interface; register windows are 0x34/0x434 without changing SC9860 windows.

Validation: five isolated AArch64 objects (hyn_core, hyn_cst92xx, i2c-sprd, pinctrl-sprd, pinctrl-sprd-sharkl5) compile successfully using existing kernel flags with I2C/pinctrl candidate definitions. No local full kernel build. Recovery verifier requires INPUT_EVDEV, I2C, controller/IRQ/pinctrl builtins and checks actual compiled DTB clocks, interrupt parent, pads, polarity and coordinates in addition to existing display/eMMC/DTB lifetime/SELinux/panic5 checks.

Preservation: existing working display, legacy eMMC RW, DTB lifecycle, permissive SELinux, panic=5 and productraw remain inherited from the authoritative base. Keep the exact safeashmem timeout120 ramdisk SHA256 ffdbcd04335273a0e8fff206cf211840754101a6224f1916763d9041b9bb154d. This source change does not replace or repack any ramdisk. CI retains the existing ccache workflow and requests recovery with benchmark=false once per candidate; push build is skipped by the remote-recovery marker.

Build provenance: the immutable source commit and run/artifact identifiers will be recorded in the final local TOUCH-PORT.md after Actions completes; the artifact source-commit.txt is authoritative for the linked Image.

Hardware limitations: compilation and final Image/DTB validation cannot prove live I2C timing, IRQ delivery, controller identification, contact tracking or recovery UI coordinate alignment. This candidate has not been booted. No scanning, current-device register writes, flashing, rebooting or partition writes are performed. A separately authorized device test must verify touch-down/move/up, all fingers and both-axis alignment, release after errors and unchanged display/storage behavior.
