/* Linux 7.3 removed pfn_t: mixed mappings now use raw PFNs. */
#ifndef PVR_PFN_COMPAT_H
#define PVR_PFN_COMPAT_H
#include <linux/mm.h>
typedef unsigned long pfn_t;
#define page_to_pfn_t(page) page_to_pfn(page)
#define phys_to_pfn_t(phys, flags) PHYS_PFN(phys)
#define pfn_to_pfn_t(pfn) (pfn)
#define pfn_t_valid(pfn) pfn_valid(pfn)
#define pfn_t_to_page(pfn) pfn_to_page(pfn)
#define pfn_t_to_pfn(pfn) (pfn)
#endif
