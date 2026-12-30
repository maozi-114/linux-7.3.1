// SPDX-License-Identifier: GPL-2.0-only
/* Temporary UWS6152 recovery diagnostic. Never enable on general kernels. */
#include <linux/blkdev.h>
#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/file.h>
#include <linux/device/bus.h>
#include <linux/kmsg_dump.h>
#include <linux/kthread.h>
#include <linux/mmc/card.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/uuid.h>

#define SLOT (50ULL * 1024 * 1024)
#define HDR 4096
#define BATCH (64 * 1024)
#define LIMIT (SLOT - HDR)
static const char owner[] = "uws6152-product-log";
static const u32 expected_cid[] = { 0x13014e53, 0x304a394e, 0x3810168b, 0x749dc600 };

static int exact_io(struct file *f, void *buf, size_t len, loff_t off, bool write)
{
 ssize_t n;
 if (off < 0 || off > 2 * SLOT || len > 2 * SLOT - off)
  return -EOVERFLOW;
 n = write ? kernel_write(f, buf, len, &off) : kernel_read(f, buf, len, &off);
 return n == len ? 0 : n < 0 ? n : -EIO;
}

/* Accept only bounded, existing v1 headers. Unknown media is never initialized. */
static int parse_header(char *h, u64 off, u64 *seq)
{
 unsigned long long s, o, l;
 char *p;
 h[HDR - 1] = 0;
 if (strncmp(h, "RECLOG-RAW v1\n", 14) ||
     sscanf(h + 14, "sequence=%llu\nslot_offset=%llu\ntext_offset=4096\nvalid_length=%llu\n", &s, &o, &l) != 3 ||
     !s || s >= S64_MAX || o != off || l > LIMIT)
  return -EINVAL;
 p = strstr(h, "\nboot_id=");
 if (!p || strlen(p + 9) < 36 || !uuid_is_valid(p + 9))
  return -EINVAL;
 *seq = s;
 return 0;
}

static int identity(struct file *f)
{
 struct block_device *b = file_bdev(f);
 struct device *parent = disk_to_dev(b->bd_disk)->parent;
 struct mmc_card *card;
 /* Check the bus before converting parent to mmc_card. */
 if (!parent || !parent->bus || strcmp(parent->bus->name, "mmc"))
  return -ENODEV;
 card = container_of(parent, struct mmc_card, dev);
 if (memcmp(card->raw_cid, expected_cid, sizeof(expected_cid)) ||
     strcmp(b->bd_disk->disk_name, "mmcblk0") || bdev_partno(b) != 38 ||
     bdev_nr_sectors(b->bd_disk->part0) != 122142720ULL ||
     b->bd_start_sect != 9793536ULL || bdev_nr_sectors(b) != 204800ULL ||
     !b->bd_meta_info || strcmp(b->bd_meta_info->volname, "product") ||
     bdev_read_only(b) || bdev_logical_block_size(b) != 512)
  return -ENODEV;
 return 0;
}

static int product_log_thread(void *unused)
{
 struct file *f = ERR_PTR(-ENODEV);
 struct kmsg_dump_iter iter;
 char *h = NULL, *buf = NULL, *line = NULL;
 uuid_t boot;
 u64 seq[2] = { 0, 0 }, base, used = 0, dropped = 0;
 int ret = -ENOMEM, attempt;
 size_t len, n;
 bool full = false;

 h = kzalloc(HDR, GFP_KERNEL);
 buf = kmalloc(BATCH, GFP_KERNEL);
 line = kmalloc(4096, GFP_KERNEL);
 if (!h || !buf || !line)
  goto out;
 /* Resolve the class device: partitions beyond MMC minors use dynamic dev_t. */
 for (attempt = 0; attempt < 60; attempt++) {
  struct device *dev = class_find_device_by_name(&block_class, "mmcblk0p38");
  if (!dev) {
   ret = -ENODEV;
   msleep(1000);
   continue;
  }
  f = bdev_file_open_by_dev(dev->devt,
       BLK_OPEN_READ | BLK_OPEN_WRITE | BLK_OPEN_EXCL |
       BLK_OPEN_RESTRICT_WRITES, (void *)owner, NULL);
  put_device(dev);
  if (!IS_ERR(f))
   break;
  ret = PTR_ERR(f);
  if (ret != -ENODEV && ret != -ENXIO && ret != -ENOENT)
   goto out;
  msleep(1000);
 }
 if (IS_ERR(f))
  goto out;
 ret = identity(f);
 if (ret)
  goto out;
 ret = exact_io(f, h, HDR, 0, false);
 if (ret)
  goto out;
 parse_header(h, 0, &seq[0]);
 ret = exact_io(f, h, HDR, SLOT, false);
 if (ret)
  goto out;
 parse_header(h, SLOT, &seq[1]);
 /* One valid v1 slot authorizes repairing its peer, never unknown media. */
 if (seq[0] == seq[1] || max(seq[0], seq[1]) >= S64_MAX - 1) {
  ret = -EINVAL;
  goto out;
 }
 base = seq[0] < seq[1] ? 0 : SLOT;
 seq[0] = max(seq[0], seq[1]) + 1;
 /* Invalidate the old header before overwriting its payload. The newest slot
  * remains untouched even if power fails before the first new commit. */
 memset(h, 0, HDR);
 ret = exact_io(f, h, HDR, base, true);
 if (!ret)
  ret = vfs_fsync(f, 0);
 if (ret)
  goto out;
 uuid_gen(&boot);
 kmsg_dump_rewind(&iter);
 while (!kthread_should_stop()) {
  n = 0;
  /* Bound each pass; IO diagnostics cannot create an unbounded self-drain. */
  while (n < BATCH - 4096 && used + n < LIMIT) {
   u64 before = iter.cur_seq;
   if (!kmsg_dump_get_line(&iter, true, line, 4096, &len))
    break;
   if (iter.cur_seq > before + 1)
    dropped += iter.cur_seq - before - 1;
   if (len > LIMIT - used - n) {
    full = true;
    break;
   }
   memcpy(buf + n, line, len);
   n += len;
  }
  if (n) {
   ret = exact_io(f, buf, n, base + HDR + used, true);
   if (ret)
    goto out;
   /* Data reaches stable storage before header publishes valid_length. */
   ret = vfs_fsync(f, 0);
   if (ret)
    goto out;
   used += n;
   memset(h, 0, HDR);
   scnprintf(h, HDR, "RECLOG-RAW v1\nsequence=%llu\nslot_offset=%llu\ntext_offset=4096\nvalid_length=%llu\nboot_id=%pUb\npolicy=kernel-worker;older-slot;stop-when-full\ndropped_records=%llu\n", seq[0], base, used, &boot, dropped);
   ret = exact_io(f, h, HDR, base, true);
   if (!ret)
    ret = vfs_fsync(f, 0);
   if (ret)
    goto out;
  }
  if (full || used == LIMIT)
   break;
  msleep(1000);
 }
 ret = 0;
out:
 /* No printk during collection. Report once after closing on terminal error. */
 if (!IS_ERR(f))
  fput(f);
 kfree(line);
 kfree(buf);
 kfree(h);
 if (ret)
  pr_err("uws6152-product-log: stopped, error=%d (no retry after IO/identity failure)\n", ret);
 return 0;
}

static int __init product_log_init(void)
{
 struct task_struct *task = kthread_run(product_log_thread, NULL, "product-log");
 return PTR_ERR_OR_ZERO(task);
}
late_initcall(product_log_init);
