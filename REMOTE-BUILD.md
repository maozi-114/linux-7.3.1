# Remote ARM64 and UWS6152 recovery builds

Full kernel compilation runs only on GitHub Actions. The phone is used for source editing, Git/API submission and static checks. No local full make/clang/link job should be restarted.

The `ARM64 kernel` workflow retains the generic defconfig build for ordinary pushes and default manual dispatches. Select `profile=recovery`, `benchmark=false` for one UWS6152 diagnostic build. A commit message containing `[remote-recovery]` skips its push build job; dispatch recovery once after that commit. The skipped push run is expected and performs no compilation.

Recovery starts from allnoconfig, merges `ci/configs/recovery-diagnostic.config`, `minimal-recovery.config`, then `recovery-integration.config`, and resolves olddefconfig. Final requirements include RD_XZ, DECOMPRESS_XZ, XZ_DEC, built-in SharkL5 clocks, SPI/ADI/hwspinlock, serial console and pstore. XZ is the final external ramdisk format; gzip/LZ4 decoding remains available. No ramdisk is embedded or uploaded.

Actions generates `board/uws6152-recovery.dtb` from the committed final DTS and PMIC dtsi before compiling Image. The embedded path is `board/uws6152-recovery.dtb`, inside the checked-out repository. It is never `../board`. The generated binary is an artifact, not a committed local blob.

The optional ARM64 entry path substitutes the embedded FDT and copies loader /chosen bootargs and external initrd bounds before the first DT scan. It is disabled in generic builds. The existing baseline already includes mutable libfdt objects (`fdt_rw`, `fdt_sw`, `fdt_empty_tree`); these were checked against the complete source and preserved.

Artifacts in `dsh-out` contain raw `Image`, `uws6152-recovery.dtb` for recovery, `kernel.config`, `source-commit.txt`, `SHA256SUMS`, compiler version, timing and ccache statistics. Recovery also exports symbol addresses and `Image-validation.json`, checking ARM64 magic, embedded DTB bytes/alignment/load bounds, image_size and mutable libfdt symbols. Profile-separated ccache persists through Actions cache restore/save.

This is a diagnostic kernel port, not a verified bootable recovery. Clock CPU secure-provider/DVFS support remains excluded. Initial DT warnings have not been resolved by schema validation. PMIC restart and initrd handoff still require device testing. No storage/UI/USB/touch functionality is promised. No final recovery packaging, original recovery backup, ramdisk, object files or credentials are committed. No flashing, reboot, misc/DTB/U-Boot partition writes or verification-protection changes are performed.

## Recovery validation fix after run 52498455837

Run https://github.com/maozi-114/linux-7.3.1/actions/runs/52498455837 at commit `9bbeeed43ecbe101afb560810babf4ac2211176b` compiled and linked successfully, including `OBJCOPY arch/arm64/boot/Image`. The post-build validator failed at `ci/verify-recovery.py:52` with `AssertionError: fdt_setprop`; this was an acceptance-check failure, not a compiler or linker error.

In this source version, `scripts/dtc/libfdt/libfdt.h` declares `fdt_setprop()` as a static inline wrapper calling `fdt_setprop_namelen()`. The uploaded artifact's `vmlinux.nm` contains `fdt_setprop_namelen`, `fdt_open_into`, and `fdt_pack`, as expected. The validator now requires those out-of-line implementations instead of requiring a symbol for the inline wrapper. All configuration, ARM64 header, embedded DTB, alignment and image-size checks remain enforced; loader code, build profiles and ccache are unchanged.

The corrected validator passed against the original failed run's downloaded artifact: raw Image 8464392 bytes, image_size 9699328 bytes, DTB 4962 bytes at Image offset 4161536, reserved DTB end offset 4174690, and all 53 required built-ins. This verifies the acceptance fix only; device boot remains untested. No local kernel compilation was performed for this repair.

The local parent directory's REMOTE-BUILD.md records the exact submitted commit, run URL and observed status after dispatch.
