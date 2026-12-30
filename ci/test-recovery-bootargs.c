/* SPDX-License-Identifier: GPL-2.0-only */
/* Execute the actual setup header against libfdt; poison loader on unmap. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libfdt.h>
#define __init
#define __initdata
#define COMMAND_LINE_SIZE 2048
#define FIX_FDT 1
#define FIX_FDT_END 0
#define PAGE_KERNEL_RO 0
#define __pgprot(x) (x)
#define pr_notice(...) ((void)0)
#define panic(...) abort()
typedef uint64_t phys_addr_t;
typedef uint64_t u64;
static char loader[16384];
char __recovery_dtb_start[16384];
__asm__(".global __recovery_dtb_end\n.set __recovery_dtb_end, __recovery_dtb_start + 16384");
static const void *fixmap_remap_fdt(phys_addr_t p, int *size, int prot)
{
 (void)p; (void)prot; *size = fdt_totalsize(loader); return loader;
}
static void memblock_reserve(phys_addr_t p, int size) { (void)p; (void)size; }
static void __set_fixmap(int i, int p, int prot)
{
 (void)i; (void)p; (void)prot; memset(loader, 0xa5, sizeof(loader));
}
#include "../arch/arm64/kernel/recovery-dtb.h"
static void merge(const char *s, const char *expected)
{
 char out[COMMAND_LINE_SIZE];
 int n = recovery_merge_bootargs(out, sizeof(out), s, strlen(s)+1, CONFIG_CMDLINE);
 assert(n == (int)strlen(out)+1);
 assert(!strcmp(out, expected));
}
static void fdt_test(bool wide)
{
 const char *input = "androidboot.hardware=ums512 androidboot.mode=normal swiotlb=1 lcd_id=0x55 firmware_class.path=/vendor/firmware \"panel=hello world\"";
 char expected[COMMAND_LINE_SIZE];
 int chosen, len;
 const void *prop;
 fdt64_t start64 = cpu_to_fdt64(0x12345000), end64 = cpu_to_fdt64(0x12445000);
 fdt32_t start32 = cpu_to_fdt32(0x12345000), end32 = cpu_to_fdt32(0x12445000);
 assert(!fdt_create_empty_tree(loader, sizeof(loader)));
 chosen = fdt_add_subnode(loader, 0, "chosen"); assert(chosen >= 0);
 assert(!fdt_setprop_string(loader, chosen, "bootargs", input));
 assert(!fdt_setprop(loader, chosen, "linux,initrd-start", wide ? (void *)&start64 : (void *)&start32, wide ? 8 : 4));
 assert(!fdt_setprop(loader, chosen, "linux,initrd-end", wide ? (void *)&end64 : (void *)&end32, wide ? 8 : 4));
 assert(!fdt_create_empty_tree(__recovery_dtb_start, sizeof(__recovery_dtb_start)));
 assert(fdt_add_subnode(__recovery_dtb_start, 0, "chosen") >= 0);
 recovery_loader_fdt = 0x88000000;
 recovery_prepare_fdt(recovery_loader_fdt);
 assert((unsigned char)loader[0] == 0xa5);
 assert(!fdt_check_header(__recovery_dtb_start));
 chosen = fdt_path_offset(__recovery_dtb_start, "/chosen"); assert(chosen >= 0);
 prop = fdt_getprop(__recovery_dtb_start, chosen, "bootargs", &len); assert(prop);
 assert(recovery_merge_bootargs(expected, sizeof(expected), input, strlen(input)+1, CONFIG_CMDLINE) == len);
 assert(!memcmp(prop, expected, len));
 assert(strstr(prop, "swiotlb=32768") && !strstr(prop, "swiotlb=1"));
 prop = fdt_getprop(__recovery_dtb_start, chosen, "linux,initrd-start", &len);
 assert(prop && len == (wide ? 8 : 4));
 assert(!memcmp(prop, wide ? (void *)&start64 : (void *)&start32, len));
 prop = fdt_getprop(__recovery_dtb_start, chosen, "linux,initrd-end", &len);
 assert(prop && len == (wide ? 8 : 4));
 assert(!memcmp(prop, wide ? (void *)&end64 : (void *)&end32, len));
}
int main(void)
{
 char expected[COMMAND_LINE_SIZE], out[COMMAND_LINE_SIZE], large[COMMAND_LINE_SIZE];
 const char *prefix = "hardware=keep xswiotlb=7 note=\"swiotlb=1 inside\"";
 snprintf(expected, sizeof(expected), "%s %s", prefix, CONFIG_CMDLINE);
 merge("hardware=keep swiotlb=1 xswiotlb=7 swiotlb=32 note=\"swiotlb=1 inside\"", expected);
 merge("hardware=keep \"swiotlb=1\" xswiotlb=7 swiotlb=\"32\" note=\"swiotlb=1 inside\"", expected);
 merge("", CONFIG_CMDLINE);
 merge(" \t swiotlb=1 \t", CONFIG_CMDLINE);
 assert(recovery_merge_bootargs(out, sizeof(out), "a\0b", 4, CONFIG_CMDLINE) == -EINVAL);
 assert(recovery_merge_bootargs(out, sizeof(out), "abc", 3, CONFIG_CMDLINE) == -EINVAL);
 assert(recovery_merge_bootargs(out, sizeof(out), "a=\"b", 5, CONFIG_CMDLINE) == -EINVAL);
 memset(large, 'x', sizeof(large)); large[sizeof(large)-1] = 0;
 assert(recovery_merge_bootargs(out, sizeof(out), large, sizeof(large), CONFIG_CMDLINE) == -E2BIG);
 size_t n = strlen(CONFIG_CMDLINE) + 1;
 assert(recovery_merge_bootargs(out, n, "", 1, CONFIG_CMDLINE) == (int)n);
 assert(recovery_merge_bootargs(out, n-1, "", 1, CONFIG_CMDLINE) == -E2BIG);
 fdt_test(false); fdt_test(true);
 puts("PASS actual recovery_prepare_fdt: loader poison/unmap, 32/64-bit initrd, effective bootargs; merge bounds/quotes/duplicates/malformed inputs");
 return 0;
}
