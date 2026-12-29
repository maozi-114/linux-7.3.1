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

## Early-map fix and optional stage markers (after 0b53d1a7)

The recovery image built from `0b53d1a78fb15924971105f8890ef6d9a8051dad` did not produce any console or pstore output on the device. Offline analysis of that artifact showed that `head.S` replaced the boot FDT argument with `__recovery_dtb_start` before `preserve_boot_args`, so `__pi_early_map_kernel()` handed the *embedded* DTB (physical address inside the loaded Image) to `map_fdt()`. `map_range()` then walked the already populated initial idmap, treated the level-2 block descriptor covering `0x80600000` as a level-3 table and wrote PTE descriptors into Image data (`_printk_rb_static_infos`), which is a deterministic corruption before any printk can run.

The fix keeps the conservative layout:

* `head.S` leaves `x0` alone, so `x21`/`__fdt_pointer`/`recovery_loader_fdt` still describe the external loader FDT, and `map_fdt()` only ever maps that external FDT at `0x85400000`, exactly like a stock boot.
* `setup_machine_fdt()` calls `recovery_prepare_fdt(dt_phys)` with the loader FDT, which reads `/chosen` through the `FIX_FDT` fixmap window, reserves the loader FDT, and then tears the whole window down (`__set_fixmap()` clear loop) so no PTE of the old mapping survives.
* `setup_machine_fdt()` then sets `dt_phys = __pa_symbol(__recovery_dtb_start)`, updates `__fdt_pointer`, and continues with the unchanged upstream path (`fixmap_remap_fdt()` + `early_init_dt_scan()` + read-only remap), so the embedded blob is consumed as an ordinary FDT and never as something `map_fdt()` has to map.

`CONFIG_ARM64_RECOVERY_EARLY_TRACE` (default `n`, enabled only by `ci/configs/recovery-diagnostic.config`) adds `recovery_early_trace` to `head.S`: with the MMU and caches still off it appends 16-byte stage records (stages 1-4 at `primary_entry`, after `preserve_boot_args`, after the initial idmap, after `__cpu_setup`) to the ramoops pmsg zone at `0x9eff8000`, using the 4.14 `persistent_ram_buffer` header (`sig 0x43474244`, start, size) and the record magic `E7REC001`. The zone is written only when it is entirely zero or already holds nothing but these records; the console zone and any existing pstore data are never modified. `ci/verify-recovery.py` now also checks the early-path symbols (`__pi_early_map_kernel`, `__pi_map_fdt`, `fixmap_remap_fdt`, `early_fixmap_init`, `__set_fixmap`, `__fdt_pointer`, `recovery_loader_fdt`, `__recovery_dtb_start/end`, `early_init_dt_scan`), requires `CONFIG_ARM64_RECOVERY_EARLY_TRACE=y` for the recovery profile, and verifies the marker instructions and stage call sites inside `Image`.
