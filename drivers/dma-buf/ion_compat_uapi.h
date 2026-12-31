/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note */
#ifndef _SPRD_ION_COMPAT_UAPI_H
#define _SPRD_ION_COMPAT_UAPI_H
#include <linux/types.h>
#include <linux/ioctl.h>
struct ion_allocation_data { __u64 len; __u32 heap_id_mask, flags, fd, unused; };
struct ion_heap_data { char name[32]; __u32 type, heap_id, reserved0, reserved1, reserved2; };
struct ion_heap_query { __u32 cnt, reserved0; __u64 heaps; __u32 reserved1, reserved2; };
/* ARM EABI and AArch64 both align these u64 fields to eight bytes. */
struct ion_phy_data { __u32 fd, padding; __u64 len, addr; };
#define ION_IOC_ALLOC _IOWR('I', 0, struct ion_allocation_data)
#define ION_IOC_HEAP_QUERY _IOWR('I', 8, struct ion_heap_query)
#define ION_IOC_PHY _IOWR('I', 9, struct ion_phy_data)
#define ION_IOC_VERSION _IOWR('I', 10, struct ion_allocation_data)
#endif
