/* SPDX-License-Identifier: GPL-2.0-only */
/* Included only by setup.c: runs after early_fixmap_init, before any DT scan. */
phys_addr_t recovery_loader_fdt __initdata;
extern char __recovery_dtb_start[], __recovery_dtb_end[];

/*
 * Drop the loader FDT mapping from the FIX_FDT window.
 *
 * FIX_FDT is the base of a dedicated window of
 * DIV_ROUND_UP(MAX_FDT_SIZE, PAGE_SIZE) + 1 pages. fixmap_remap_fdt() only
 * writes the PTEs it needs, so re-mapping the same window for a smaller blob
 * would leave the tail of the previous (loader) mapping behind. Clear every
 * PTE instead: after this call nothing in the fixmap points at the loader
 * FDT any more.
 */
static void __init recovery_unmap_fdt_window(void)
{
	int idx;

	for (idx = FIX_FDT; idx > FIX_FDT_END; idx--)
		__set_fixmap(idx, 0, __pgprot(0));
}

/*
 * Copy the loader FDT's /chosen state into the DTB embedded in the Image.
 *
 * The loader FDT is mapped read-only at FIX_FDT only for the duration of the
 * reads below; every value that is needed later is copied into static
 * __initdata first, so no pointer into the loader mapping survives the unmap
 * that follows. The embedded DTB is then consumed through the ordinary
 * FIX_FDT path by setup_machine_fdt(), exactly like an external fdt would be.
 */
static void __init recovery_prepare_fdt(phys_addr_t loader_fdt)
{
	static char args[COMMAND_LINE_SIZE] __initdata;
	fdt64_t bounds[2];
	const void *old, *prop;
	void *dst = __recovery_dtb_start;
	int size = 0, chosen, len, args_len = 0, ret;
	int bounds_len[2] = { 0, 0 };
	const char * const names[] = { "linux,initrd-start", "linux,initrd-end" };
	int i;

	if (!loader_fdt || loader_fdt != recovery_loader_fdt)
		panic("recovery-dtb: loader FDT %pa does not match boot args %pa",
		      &loader_fdt, &recovery_loader_fdt);

	old = fixmap_remap_fdt(loader_fdt, &size, PAGE_KERNEL_RO);
	if (!old || fdt_check_header(old))
		panic("recovery-dtb: invalid loader FDT; refusing lost initrd handoff");
	chosen = fdt_path_offset(old, "/chosen");
	if (chosen < 0)
		panic("recovery-dtb: loader /chosen missing");
	prop = fdt_getprop(old, chosen, "bootargs", &len);
	if (prop) {
		if (len <= 0 || len > sizeof(args) || ((const char *)prop)[len - 1])
			panic("recovery-dtb: invalid/oversized loader bootargs");
		memcpy(args, prop, len);
		args_len = len;
	}
	for (i = 0; i < 2; i++) {
		prop = fdt_getprop(old, chosen, names[i], &len);
		if (!prop || (len != sizeof(fdt32_t) && len != sizeof(fdt64_t)))
			panic("recovery-dtb: loader initrd bounds missing/invalid");
		memcpy(&bounds[i], prop, len);
		bounds_len[i] = len;
	}
	{
		u64 start, end;
		start = bounds_len[0] == 4 ? fdt32_ld((const fdt32_t *)&bounds[0]) : fdt64_ld(&bounds[0]);
		end = bounds_len[1] == 4 ? fdt32_ld((const fdt32_t *)&bounds[1]) : fdt64_ld(&bounds[1]);
		if (!start || end <= start)
			panic("recovery-dtb: invalid initrd range");
	}
	/*
	 * Nothing below dereferences "old" any more. Reserve the loader FDT the
	 * way an unmodified boot would have, then tear its mapping down so the
	 * embedded blob cannot inherit a stale FIX_FDT mapping.
	 */
	memblock_reserve(loader_fdt, size);
	recovery_unmap_fdt_window();

	/* dst is the writable kernel mapping, not the old FIX_FDT mapping. */
	ret = fdt_open_into(dst, dst, __recovery_dtb_end - __recovery_dtb_start);
	if (ret)
		panic("recovery-dtb: embedded FDT expansion failed: %d", ret);
	chosen = fdt_path_offset(dst, "/chosen");
	if (chosen < 0)
		panic("recovery-dtb: embedded /chosen missing");
	for (i = 0; i < 2; i++)
		if (fdt_setprop(dst, chosen, names[i], &bounds[i], bounds_len[i]))
			panic("recovery-dtb: cannot copy initrd bounds");
	/* Keep recovery mode flags, then append explicit diagnostic policy. */
	{
		const char diag[] = " earlycon=sprd_serial,0x70100000,115200n8 console=ttyS1,115200n8 keep_bootcon clk_ignore_unused loglevel=8 ignore_loglevel panic=5 enforcing=0 androidboot.selinux=permissive";
		size_t used = args_len ? args_len - 1 : 0;

		if (used + sizeof(diag) > sizeof(args))
			panic("recovery-dtb: bootargs plus diagnostics too large");
		memcpy(args + used, diag, sizeof(diag));
		if (fdt_setprop(dst, chosen, "bootargs", args, used + sizeof(diag)))
			panic("recovery-dtb: cannot copy bootargs");
	}
	if (fdt_pack(dst))
		panic("recovery-dtb: cannot pack FDT");
	pr_notice("logpersist-v1: stage=loader-fdt-ready; standard ramoops, no raw trace\n");
	/*
	 * FIX_FDT is now empty; setup_machine_fdt() maps the embedded DTB
	 * (__pa_symbol(__recovery_dtb_start)) there and normal early DT scan
	 * consumes the merged chosen exactly once.
	 */
}
