// SPDX-License-Identifier: GPL-2.0
/*
 * DMABUF CMA heap exporter
 *
 * Copyright (C) 2012, 2019, 2020 Linaro Ltd.
 * Author: <benjamin.gaignard@linaro.org> for ST-Ericsson.
 *
 * Also utilizing parts of Andrew Davis' SRAM heap:
 * Copyright (C) 2019 Texas Instruments Incorporated - http://www.ti.com/
 *	Andrew F. Davis <afd@ti.com>
 */

#define pr_fmt(fmt) "cma_heap: " fmt

#include <linux/cma.h>
#include <linux/dma-buf.h>
#include <linux/compat.h>
#include <linux/file.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>
#include "ion_compat_uapi.h"
#include <linux/dma-map-ops.h>
#include <linux/err.h>
#include <linux/highmem.h>
#include <linux/io.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_reserved_mem.h>
#include <linux/scatterlist.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#define DEFAULT_CMA_NAME "default_cma_region"

struct cma_heap_buffer {
	struct cma *cma;
	bool cached;
	struct list_head attachments;
	struct mutex lock;
	unsigned long len;
	struct page *cma_pages;
	struct page **pages;
	pgoff_t pagecount;
	int vmap_cnt;
	void *vaddr;
};

struct dma_heap_attachment {
	struct device *dev;
	struct sg_table table;
	struct list_head list;
	bool mapped;
	enum dma_data_direction direction;
};

static int cma_heap_attach(struct dma_buf *dmabuf,
			   struct dma_buf_attachment *attachment)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	struct dma_heap_attachment *a;
	int ret;

	a = kzalloc_obj(*a);
	if (!a)
		return -ENOMEM;

	ret = sg_alloc_table_from_pages(&a->table, buffer->pages,
					buffer->pagecount, 0,
					buffer->pagecount << PAGE_SHIFT,
					GFP_KERNEL);
	if (ret) {
		kfree(a);
		return ret;
	}

	a->dev = attachment->dev;
	INIT_LIST_HEAD(&a->list);
	a->mapped = false;

	attachment->priv = a;

	mutex_lock(&buffer->lock);
	list_add(&a->list, &buffer->attachments);
	mutex_unlock(&buffer->lock);

	return 0;
}

static void cma_heap_detach(struct dma_buf *dmabuf,
			    struct dma_buf_attachment *attachment)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	struct dma_heap_attachment *a = attachment->priv;

	mutex_lock(&buffer->lock);
	list_del(&a->list);
	mutex_unlock(&buffer->lock);

	sg_free_table(&a->table);
	kfree(a);
}

static struct sg_table *cma_heap_map_dma_buf(struct dma_buf_attachment *attachment,
					     enum dma_data_direction direction)
{
	struct dma_heap_attachment *a = attachment->priv;
	struct sg_table *table = &a->table;
	int ret;

	struct cma_heap_buffer *buffer = attachment->dmabuf->priv;

	mutex_lock(&buffer->lock);
	ret = dma_map_sgtable(attachment->dev, table, direction, 0);
	if (!ret) {
		a->mapped = true;
		a->direction = direction;
	}
	mutex_unlock(&buffer->lock);
	return ret ? ERR_PTR(ret) : table;
}

static void cma_heap_unmap_dma_buf(struct dma_buf_attachment *attachment,
				   struct sg_table *table,
				   enum dma_data_direction direction)
{
	struct dma_heap_attachment *a = attachment->priv;

	struct cma_heap_buffer *buffer = attachment->dmabuf->priv;

	mutex_lock(&buffer->lock);
	a->mapped = false;
	dma_unmap_sgtable(attachment->dev, table, direction, 0);
	mutex_unlock(&buffer->lock);
}

static int cma_heap_dma_buf_begin_cpu_access(struct dma_buf *dmabuf,
					     enum dma_data_direction direction)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	struct dma_heap_attachment *a;

	mutex_lock(&buffer->lock);

	/* Also cover buffers with no currently mapped attachment. */
	if (buffer->cached)
		arch_sync_dma_for_cpu(page_to_phys(buffer->cma_pages),
				      buffer->len, direction);
	arch_sync_dma_flush();
	if (buffer->vmap_cnt)
		invalidate_kernel_vmap_range(buffer->vaddr, buffer->len);

	list_for_each_entry(a, &buffer->attachments, list) {
		if (!a->mapped)
			continue;
		dma_sync_sgtable_for_cpu(a->dev, &a->table, a->direction);
	}
	mutex_unlock(&buffer->lock);

	return 0;
}

static int cma_heap_dma_buf_end_cpu_access(struct dma_buf *dmabuf,
					   enum dma_data_direction direction)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	struct dma_heap_attachment *a;

	mutex_lock(&buffer->lock);

	if (buffer->vmap_cnt)
		flush_kernel_vmap_range(buffer->vaddr, buffer->len);
	if (buffer->cached)
		arch_sync_dma_for_device(page_to_phys(buffer->cma_pages),
					 buffer->len, direction);
	arch_sync_dma_flush();

	list_for_each_entry(a, &buffer->attachments, list) {
		if (!a->mapped)
			continue;
		dma_sync_sgtable_for_device(a->dev, &a->table, a->direction);
	}
	mutex_unlock(&buffer->lock);

	return 0;
}

static vm_fault_t cma_heap_vm_fault(struct vm_fault *vmf)
{
	struct vm_area_struct *vma = vmf->vma;
	struct cma_heap_buffer *buffer = vma->vm_private_data;

	if (vmf->pgoff >= buffer->pagecount)
		return VM_FAULT_SIGBUS;

	return vmf_insert_pfn(vma, vmf->address, page_to_pfn(buffer->pages[vmf->pgoff]));
}

static const struct vm_operations_struct dma_heap_vm_ops = {
	.fault = cma_heap_vm_fault,
};

static int cma_heap_mmap(struct dma_buf *dmabuf, struct vm_area_struct *vma)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;

	if ((vma->vm_flags & (VM_SHARED | VM_MAYSHARE)) == 0 ||
	    vma->vm_pgoff > buffer->pagecount ||
	    vma_pages(vma) > buffer->pagecount - vma->vm_pgoff)
		return -EINVAL;

	vm_flags_set(vma, VM_IO | VM_PFNMAP | VM_DONTEXPAND | VM_DONTDUMP);

	if (!buffer->cached)
		vma->vm_page_prot = pgprot_writecombine(vma->vm_page_prot);
	vma->vm_ops = &dma_heap_vm_ops;
	vma->vm_private_data = buffer;

	return 0;
}

static void *cma_heap_do_vmap(struct cma_heap_buffer *buffer)
{
	void *vaddr;

	vaddr = vmap(buffer->pages, buffer->pagecount, VM_MAP, buffer->cached ? PAGE_KERNEL : pgprot_writecombine(PAGE_KERNEL));
	if (!vaddr)
		return ERR_PTR(-ENOMEM);

	return vaddr;
}

static int cma_heap_vmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	void *vaddr;
	int ret = 0;

	mutex_lock(&buffer->lock);
	if (buffer->vmap_cnt) {
		buffer->vmap_cnt++;
		iosys_map_set_vaddr(map, buffer->vaddr);
		goto out;
	}

	vaddr = cma_heap_do_vmap(buffer);
	if (IS_ERR(vaddr)) {
		ret = PTR_ERR(vaddr);
		goto out;
	}
	buffer->vaddr = vaddr;
	buffer->vmap_cnt++;
	iosys_map_set_vaddr(map, buffer->vaddr);
out:
	mutex_unlock(&buffer->lock);

	return ret;
}

static void cma_heap_vunmap(struct dma_buf *dmabuf, struct iosys_map *map)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;

	mutex_lock(&buffer->lock);
	if (!--buffer->vmap_cnt) {
		vunmap(buffer->vaddr);
		buffer->vaddr = NULL;
	}
	mutex_unlock(&buffer->lock);
	iosys_map_clear(map);
}

static void cma_heap_dma_buf_release(struct dma_buf *dmabuf)
{
	struct cma_heap_buffer *buffer = dmabuf->priv;
	struct cma *cma = buffer->cma;

	if (buffer->vmap_cnt > 0) {
		WARN(1, "%s: buffer still mapped in the kernel\n", __func__);
		vunmap(buffer->vaddr);
		buffer->vaddr = NULL;
	}

	/* free page list */
	kfree(buffer->pages);
	/* release memory */
	cma_release(cma, buffer->cma_pages, buffer->pagecount);
	kfree(buffer);
}

static const struct dma_buf_ops cma_heap_buf_ops = {
	.attach = cma_heap_attach,
	.detach = cma_heap_detach,
	.map_dma_buf = cma_heap_map_dma_buf,
	.unmap_dma_buf = cma_heap_unmap_dma_buf,
	.begin_cpu_access = cma_heap_dma_buf_begin_cpu_access,
	.end_cpu_access = cma_heap_dma_buf_end_cpu_access,
	.mmap = cma_heap_mmap,
	.vmap = cma_heap_vmap,
	.vunmap = cma_heap_vunmap,
	.release = cma_heap_dma_buf_release,
};

static struct dma_buf *ion_allocate(unsigned long len, u32 flags)
{
	struct cma *cma = dev_get_cma_area(NULL);
	struct cma_heap_buffer *buffer;
	DEFINE_DMA_BUF_EXPORT_INFO(exp_info);
	size_t size = PAGE_ALIGN(len);
	pgoff_t pagecount = size >> PAGE_SHIFT;
	unsigned long align = get_order(size);
	struct page *cma_pages;
	struct dma_buf *dmabuf;
	int ret = -ENOMEM;
	pgoff_t pg;

	if (!cma)
		return ERR_PTR(-ENODEV);
	buffer = kzalloc_obj(*buffer);
	if (!buffer)
		return ERR_PTR(-ENOMEM);

	INIT_LIST_HEAD(&buffer->attachments);
	mutex_init(&buffer->lock);
	buffer->len = size;

	if (align > CONFIG_CMA_ALIGNMENT)
		align = CONFIG_CMA_ALIGNMENT;

	cma_pages = cma_alloc(cma, pagecount, align, false);
	if (!cma_pages) {
		pr_warn_ratelimited("ION allocation failed: %lu pages, align %lu, task %s[%d]\n",
				    pagecount, align, current->comm, current->pid);
		goto free_buffer;
	}

	/* Clear the cma pages */
	if (PageHighMem(cma_pages)) {
		unsigned long nr_clear_pages = pagecount;
		struct page *page = cma_pages;

		while (nr_clear_pages > 0) {
			clear_highpage(page);
			/*
			 * Avoid wasting time zeroing memory if the process
			 * has been killed by SIGKILL.
			 */
			if (fatal_signal_pending(current))
				goto free_cma;
			page++;
			nr_clear_pages--;
		}
	} else {
		clear_pages(page_address(cma_pages), pagecount);
	}

	buffer->pages = kmalloc_objs(*buffer->pages, pagecount);
	if (!buffer->pages) {
		ret = -ENOMEM;
		goto free_cma;
	}

	for (pg = 0; pg < pagecount; pg++)
		buffer->pages[pg] = &cma_pages[pg];

	buffer->cma_pages = cma_pages;
	buffer->cma = cma;
	buffer->cached = flags & 1;
	buffer->pagecount = pagecount;
	/* Clear through the linear cached alias before any WC user mapping. */
	arch_sync_dma_for_device(page_to_phys(cma_pages), size, DMA_BIDIRECTIONAL);
	arch_sync_dma_flush();

	/* create the dmabuf */
	exp_info.exp_name = "sprd-ion-cma";
	exp_info.ops = &cma_heap_buf_ops;
	exp_info.size = buffer->len;
	exp_info.flags = O_RDWR | O_CLOEXEC;
	exp_info.priv = buffer;
	dmabuf = dma_buf_export(&exp_info);
	if (IS_ERR(dmabuf)) {
		ret = PTR_ERR(dmabuf);
		goto free_pages;
	}
	return dmabuf;

free_pages:
	kfree(buffer->pages);
free_cma:
	cma_release(cma, cma_pages, pagecount);
free_buffer:
	kfree(buffer);

	return ERR_PTR(ret);
}


/* Legacy IDs and names are ABI selectors, not fixed carveout reservations.
 * All four share the default nonsecure CMA pool; type DMA describes backing.
 * In particular system is deliberately stronger (contiguous) than old ION.
 */
static const struct ion_heap_data ion_heaps[] = {
	{ .name = "carveout_fb", .type = 4, .heap_id = 3 },
	{ .name = "carveout_overlay", .type = 4, .heap_id = 2 },
	{ .name = "carveout_mm", .type = 4, .heap_id = 1 },
	{ .name = "system", .type = 4, .heap_id = 0 },
};

static long ion_compat_ioctl(struct file *file, unsigned int cmd,
			     unsigned long arg)
{
	void __user *up = (void __user *)arg;

	switch (cmd) {
	case ION_IOC_ALLOC: {
		struct ion_allocation_data a;
		struct dma_buf *db;
		int fd;

		if (copy_from_user(&a, up, sizeof(a)))
			return -EFAULT;
		/* Bit 1 is the old CACHED_NEEDS_SYNC hint; never ignore secure. */
		if (!a.len || a.len > ULONG_MAX - (PAGE_SIZE - 1) ||
		    !(a.heap_id_mask & 0x0fU) ||
		    (a.flags & ~3U))
			return -EINVAL;
		db = ion_allocate(PAGE_ALIGN((unsigned long)a.len), a.flags);
		if (IS_ERR(db))
			return PTR_ERR(db);
		/* Reserve first, copy result, install last: no fd leak on EFAULT. */
		fd = get_unused_fd_flags(O_CLOEXEC);
		if (fd < 0) {
			dma_buf_put(db);
			return fd;
		}
		a.fd = fd;
		a.unused = 0;
		if (copy_to_user(up, &a, sizeof(a))) {
			put_unused_fd(fd);
			dma_buf_put(db);
			return -EFAULT;
		}
		fd_install(fd, db->file);
		return 0;
	}
	case ION_IOC_HEAP_QUERY: {
		struct ion_heap_query q;
		u32 count;

		if (copy_from_user(&q, up, sizeof(q)))
			return -EFAULT;
		if (q.reserved0 || q.reserved1 || q.reserved2)
			return -EINVAL;
		count = dev_get_cma_area(NULL) ? ARRAY_SIZE(ion_heaps) : 0;
		if (!q.heaps) {
			q.cnt = count;
		} else {
			q.cnt = min(q.cnt, count);
			if (copy_to_user(u64_to_user_ptr(q.heaps), ion_heaps,
					 q.cnt * sizeof(ion_heaps[0])))
				return -EFAULT;
		}
		return copy_to_user(up, &q, sizeof(q)) ? -EFAULT : 0;
	}
	case ION_IOC_PHY: {
		struct ion_phy_data p;
		struct dma_buf *db;
		struct cma_heap_buffer *b;

		if (copy_from_user(&p, up, sizeof(p)))
			return -EFAULT;
		db = dma_buf_get(p.fd);
		if (IS_ERR(db))
			return PTR_ERR(db);
		/* Never interpret another exporter's private data as our buffer. */
		if (db->ops != &cma_heap_buf_ops) {
			dma_buf_put(db);
			return -EINVAL;
		}
		b = db->priv;
		p.padding = 0;
		p.len = b->len;
		p.addr = page_to_phys(b->cma_pages);
		dma_buf_put(db);
		return copy_to_user(up, &p, sizeof(p)) ? -EFAULT : 0;
	}
	case ION_IOC_VERSION: {
		/* Original vendor ABI is a presence probe, no version payload. */
		struct ion_allocation_data a;

		if (copy_from_user(&a, up, sizeof(a)))
			return -EFAULT;
		return copy_to_user(up, &a, sizeof(a)) ? -EFAULT : 0;
	}
	default:
		/* Includes legacy FREE probe: libion must select fd-only ABI. */
		return -ENOTTY;
	}
}

static const struct file_operations ion_compat_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = ion_compat_ioctl,
#ifdef CONFIG_COMPAT
	.compat_ioctl = compat_ptr_ioctl,
#endif
	.llseek = noop_llseek,
};
static struct miscdevice ion_compat_dev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "ion",
	.fops = &ion_compat_fops,
	/* Matches Android's ueventd ownership/mode rule for /dev/ion. */
	.mode = 0660,
};
static int __init ion_compat_init(void)
{
	if (!dev_get_cma_area(NULL))
		return -ENODEV;
	return misc_register(&ion_compat_dev);
}
device_initcall(ion_compat_init);
MODULE_DESCRIPTION("SPRD fd-only ION ABI backed by real CMA dma-bufs");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("DMA_BUF");
