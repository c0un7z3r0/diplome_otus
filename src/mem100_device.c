// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/module.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/highmem.h>
#include <linux/vmalloc.h>
#include <linux/spinlock.h>
#include <linux/version.h>
#include "mem3x100_device.h"
#include "mem3x100_device_ioctl.h"
#include <linux/uaccess.h>
#include <linux/capability.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/device.h>

/* Load-time policy: immutable while requests can be in flight. */
static bool protect_mbr = true;
module_param(protect_mbr, bool, 0444);
MODULE_PARM_DESC(protect_mbr, "Protect MBR and reserved sectors from writes");

static u8 *storage;
static struct gendisk *disk;
static struct blk_mq_tag_set tag_set;
/* Separate locks avoid holding the storage lock during statistics access. */
static DEFINE_SPINLOCK(storage_lock);
static DEFINE_SPINLOCK(stats_lock);
static struct mem3x100_stats stats;

/**
 * mem3x100_stats_snapshot - Capture a consistent set of device counters.
 *
 * The statistics lock serializes snapshots, updates and resets. Capacity
 * is immutable and is supplied separately from the mutable counters.
 *
 * Return: A by-value snapshot of the device-wide statistics.
 */
static struct mem3x100_stats mem3x100_stats_snapshot(void)
{
    struct mem3x100_stats copy;
    unsigned long flags;

    spin_lock_irqsave(&stats_lock, flags);
    copy = stats;
    spin_unlock_irqrestore(&stats_lock, flags);
    copy.capacity_bytes = MEM3X100_CAPACITY_BYTES;
    return copy;
}

/**
 * mem3x100_queue_rq - Complete a block request against the RAM backing store.
 * @hctx: Hardware queue context (unused by this single-queue driver).
 * @bd: Queue data containing the request to process.
 *
 * Validate the entire request before copying any segment. Storage locking
 * serializes individual segment copies, not entire multi-segment requests.
 * Flushes need no backing-store operation because storage is volatile RAM.
 * Only successful read/write requests contribute to the statistics.
 *
 * Return: BLK_STS_OK after completing the request; the actual I/O status
 * is passed to blk_mq_end_request().
 */
static blk_status_t mem3x100_queue_rq(struct blk_mq_hw_ctx *hctx,
                                   const struct blk_mq_queue_data *bd)
{
    struct request *rq = bd->rq;
    struct req_iterator iter;
    struct bio_vec bvec;
    u64 offset = (u64)blk_rq_pos(rq) * SECTOR_SIZE;
    u64 length = blk_rq_bytes(rq);
    unsigned int op = req_op(rq);
    unsigned long flags;
    blk_status_t status = BLK_STS_OK;

    blk_mq_start_request(rq);
    if (op == REQ_OP_FLUSH)
        goto finish;
    if (op != REQ_OP_READ && op != REQ_OP_WRITE) {
        status = BLK_STS_NOTSUPP;
        goto finish;
    }
    /* Subtraction avoids overflow in offset + length. */
    if (offset > MEM3X100_CAPACITY_BYTES ||
        length > MEM3X100_CAPACITY_BYTES - offset) {
        status = BLK_STS_IOERR;
        goto finish;
    }
    /* Keep the MBR and alignment gap immutable, even via the whole disk. */
    if (protect_mbr && op == REQ_OP_WRITE && length &&
        offset < MEM3X100_RESERVED_BYTES) {
        status = BLK_STS_IOERR;
        goto finish;
    }
    /* Request pages may require a temporary CPU mapping. */
    rq_for_each_segment(bvec, rq, iter) {
        void *mapped = kmap_local_page(bvec.bv_page);
        u8 *buffer = (u8 *)mapped + bvec.bv_offset;

        spin_lock_irqsave(&storage_lock, flags);
        if (op == REQ_OP_WRITE)
            memcpy(storage + offset, buffer, bvec.bv_len);
        else
            memcpy(buffer, storage + offset, bvec.bv_len);
        spin_unlock_irqrestore(&storage_lock, flags);
        kunmap_local(mapped);
        offset += bvec.bv_len;
    }
    spin_lock_irqsave(&stats_lock, flags);
    if (op == REQ_OP_READ) {
        stats.read_requests++;
        stats.bytes_read += length;
    } else {
        stats.write_requests++;
        stats.bytes_written += length;
    }
    spin_unlock_irqrestore(&stats_lock, flags);
finish:
    blk_mq_end_request(rq, status);
    return BLK_STS_OK;
}

static const struct blk_mq_ops mq_ops = {
    .queue_rq = mem3x100_queue_rq,
};

/**
 * mem3x100_ioctl - Handle device-wide statistics commands.
 * @bdev: Block device on which the command was issued.
 * @mode: Open mode supplied by the block layer (unused).
 * @cmd: Encoded ioctl command, including the ABI structure size.
 * @arg: Userspace destination pointer for GET; unused for RESET.
 *
 * Reset requires CAP_SYS_ADMIN.
 * Copying to userspace occurs outside the statistics lock.
 *
 * Return: 0 on success, -EFAULT for an invalid user buffer, -EPERM for
 * an unauthorized reset, or -ENOTTY for an unsupported command.
 */
static int mem3x100_ioctl(struct block_device *bdev, blk_mode_t mode,
                        unsigned int cmd, unsigned long arg)
{
    struct mem3x100_stats copy;
    unsigned long flags;

    switch (cmd) {
    case MEM3X100_GET_STATS:
        copy = mem3x100_stats_snapshot();
        return copy_to_user((void __user *)arg, &copy, sizeof(copy)) ? -EFAULT : 0;
    case MEM3X100_RESET_STATS:
        if (!capable(CAP_SYS_ADMIN))
            return -EPERM;
        spin_lock_irqsave(&stats_lock, flags);
        memset(&stats, 0, sizeof(stats));
        spin_unlock_irqrestore(&stats_lock, flags);
        return 0;
    default:
        return -ENOTTY;
    }
}

static const struct block_device_operations mem3x100_fops = {
    .ioctl = mem3x100_ioctl,
#ifdef CONFIG_COMPAT
    .compat_ioctl = blkdev_compat_ptr_ioctl,
#endif
    .owner = THIS_MODULE,
};

/* MBR entries use little-endian 512-byte LBA units. */
/**
 * mem3x100_mbr_init - Populate the DOS partition table in zeroed storage.
 *
 * Create three Linux-type primary partitions after the 1 MiB alignment
 * gap. Encode start and length as little-endian LBA values and append
 * the MBR signature. Called before the disk is published to the block layer.
 */
static void mem3x100_mbr_init(void)
{
    unsigned int i;

    for (i = 0; i < 3; i++) {
        u8 *entry = storage + 446 + i * 16;
        u32 start = MEM3X100_RESERVED_BYTES / SECTOR_SIZE + i * (MEM3X100_PART_BYTES / SECTOR_SIZE);
        u32 count = MEM3X100_PART_BYTES / SECTOR_SIZE;
        unsigned int j;

        entry[4] = 0x83;
        for (j = 0; j < 4; j++) {
            entry[8 + j] = start >> (8 * j);
            entry[12 + j] = count >> (8 * j);
        }
    }
    storage[510] = 0x55;
    storage[511] = 0xaa;
}

static struct proc_dir_entry *mem3x100_proc;

/**
 * mem3x100_proc_show - Export a snapshot and the configured disk layout.
 * @m: Sequential file output context.
 * @unused: Iterator argument, unused by the single-record implementation.
 *
 * Return: 0 after emitting the record.
 */
static int mem3x100_proc_show(struct seq_file *m, void *unused)
{
    struct mem3x100_stats copy = mem3x100_stats_snapshot();

    seq_printf(m, "capacity_bytes: %llu\nread_requests: %llu\nwrite_requests: %llu\n",
               MEM3X100_CAPACITY_BYTES, copy.read_requests, copy.write_requests);
    seq_printf(m, "bytes_read: %llu\nbytes_written: %llu\n"
               "disk: /dev/%s\npartitions: /dev/xda1 /dev/xda2 /dev/xda3\n"
               "partition_size_mib: %llu\n",
               copy.bytes_read, copy.bytes_written, MEM3X100_DISK_NAME,
               MEM3X100_PART_BYTES / (1024 * 1024));
    return 0;
}

static struct class *mem3x100_class;

/**
 * read_requests_show - Export the successful read request count.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t read_requests_show(const struct class *class,
                                  const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", mem3x100_stats_snapshot().read_requests);
}
static CLASS_ATTR_RO(read_requests);

/**
 * write_requests_show - Export the successful write request count.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t write_requests_show(const struct class *class,
                                   const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", mem3x100_stats_snapshot().write_requests);
}
static CLASS_ATTR_RO(write_requests);

/**
 * capacity_bytes_show - Export the total disk capacity in bytes.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t capacity_bytes_show(const struct class *class,
                                   const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", MEM3X100_CAPACITY_BYTES);
}
static CLASS_ATTR_RO(capacity_bytes);


/**
 * bytes_read_show - Export the successful read byte count.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t bytes_read_show(const struct class *class,
                                  const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", mem3x100_stats_snapshot().bytes_read);
}
static CLASS_ATTR_RO(bytes_read);

/**
 * bytes_written_show - Export the successful write byte count.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t bytes_written_show(const struct class *class,
                                  const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", mem3x100_stats_snapshot().bytes_written);
}
static CLASS_ATTR_RO(bytes_written);

/**
 * partition_size_mib_show - Export the configured partition size in MiB.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t partition_size_mib_show(const struct class *class,
                                  const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", MEM3X100_PART_BYTES / (1024 * 1024));
}
static CLASS_ATTR_RO(partition_size_mib);

/**
 * capacity_mib_show - Export the total disk capacity in MiB.
 * @class: Owning sysfs class.
 * @attr: Attribute being read.
 * @buf: Sysfs output buffer.
 *
 * Return: Number of bytes emitted, including the newline.
 */
static ssize_t capacity_mib_show(const struct class *class,
                                  const struct class_attribute *attr, char *buf)
{
    return sysfs_emit(buf, "%llu\n", MEM3X100_CAPACITY_BYTES / (1024 * 1024));
}
static CLASS_ATTR_RO(capacity_mib);

/**
 * mem3x100_init - Allocate and publish the RAM disk and reporting interfaces.
 *
 * Initialize the backing store before publishing the disk so partition
 * scanning can read a valid MBR. Unwind acquired resources in reverse
 * order on failure.
 *
 * Return: 0 on success or a negative errno on failure.
 */
static int __init mem3x100_init(void)
{
    int ret;

    storage = vzalloc(MEM3X100_CAPACITY_BYTES);
    if (!storage)
        return -ENOMEM;

    mem3x100_mbr_init();
    tag_set.ops = &mq_ops;
    tag_set.nr_hw_queues = 1;
    tag_set.queue_depth = 128;
    tag_set.numa_node = NUMA_NO_NODE;
    tag_set.flags = 0;
    ret = blk_mq_alloc_tag_set(&tag_set);
    if (ret)
        goto err_storage;

/* Newer kernels accept queue limits as an additional argument. */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 9, 0)
    disk = blk_mq_alloc_disk(&tag_set, NULL, NULL);
#else
    disk = blk_mq_alloc_disk(&tag_set, NULL);
#endif
    if (IS_ERR(disk)) {
        ret = PTR_ERR(disk);
        goto err_tags;
    }
    disk->fops = &mem3x100_fops;
    /* Extended dev_t allocation supports partition scanning. */
    strscpy(disk->disk_name, MEM3X100_DISK_NAME, sizeof(disk->disk_name));
    set_capacity(disk, MEM3X100_CAPACITY_BYTES / SECTOR_SIZE);
    ret = add_disk(disk);
    if (ret)
        goto err_disk;
    mem3x100_proc = proc_create_single(MEM3X100_DEVICE_NAME, 0444, NULL, mem3x100_proc_show);
    if (!mem3x100_proc) {
        ret = -ENOMEM;
        goto err_added;
    }
    mem3x100_class = class_create(MEM3X100_DEVICE_NAME);
    if (IS_ERR(mem3x100_class)) {
        ret = PTR_ERR(mem3x100_class);
        goto err_proc;
    }
    ret = class_create_file(mem3x100_class, &class_attr_read_requests);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_write_requests);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_capacity_bytes);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_bytes_read);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_bytes_written);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_partition_size_mib);
    if (ret)
        goto err_class;
    ret = class_create_file(mem3x100_class, &class_attr_capacity_mib);
    if (ret)
        goto err_class;
    pr_info(MEM3X100_DEVICE_NAME ": /dev/%s (301 MiB) loaded\n", MEM3X100_DISK_NAME);
    return 0;

/* Each label releases only resources acquired before that failure. */
err_class:
    class_destroy(mem3x100_class);
err_proc:
    proc_remove(mem3x100_proc);
err_added:
    del_gendisk(disk);
err_disk:
    put_disk(disk);
err_tags:
    blk_mq_free_tag_set(&tag_set);
err_storage:
    vfree(storage);
    return ret;
}

/**
 * mem3x100_exit - Remove public interfaces and release backing resources.
 *
 * Remove the disk before releasing its queue tags and backing memory.
 */
static void __exit mem3x100_exit(void)
{
    class_destroy(mem3x100_class);
    proc_remove(mem3x100_proc);
    del_gendisk(disk);
    put_disk(disk);
    blk_mq_free_tag_set(&tag_set);
    vfree(storage);
    pr_info(MEM3X100_DEVICE_NAME ": unloaded\n");
}

module_init(mem3x100_init);
module_exit(mem3x100_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Educational RAM block device");
