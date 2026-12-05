// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/module.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/highmem.h>
#include <linux/vmalloc.h>
#include <linux/spinlock.h>
#include <linux/version.h>
#include "mem100_device.h"

static u8 *storage;
static struct gendisk *disk;
static struct blk_mq_tag_set tag_set;
static DEFINE_SPINLOCK(storage_lock);

static blk_status_t mem100_queue_rq(struct blk_mq_hw_ctx *hctx,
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
    if (offset > MEM100_CAPACITY_BYTES ||
        length > MEM100_CAPACITY_BYTES - offset) {
        status = BLK_STS_IOERR;
        goto finish;
    }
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
finish:
    blk_mq_end_request(rq, status);
    return BLK_STS_OK;
}

static const struct blk_mq_ops mq_ops = {
    .queue_rq = mem100_queue_rq,
};

static const struct block_device_operations mem100_fops = {
    .owner = THIS_MODULE,
};

static int __init mem100_init(void)
{
    int ret;

    storage = vzalloc(MEM100_CAPACITY_BYTES);
    if (!storage)
        return -ENOMEM;

    tag_set.ops = &mq_ops;
    tag_set.nr_hw_queues = 1;
    tag_set.queue_depth = 128;
    tag_set.numa_node = NUMA_NO_NODE;
    tag_set.flags = 0;
    ret = blk_mq_alloc_tag_set(&tag_set);
    if (ret)
        goto err_storage;

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 9, 0)
    disk = blk_mq_alloc_disk(&tag_set, NULL, NULL);
#else
    disk = blk_mq_alloc_disk(&tag_set, NULL);
#endif
    if (IS_ERR(disk)) {
        ret = PTR_ERR(disk);
        goto err_tags;
    }
    disk->fops = &mem100_fops;
    disk->flags |= GENHD_FL_NO_PART;
    strscpy(disk->disk_name, MEM100_DISK_NAME, sizeof(disk->disk_name));
    set_capacity(disk, MEM100_CAPACITY_BYTES / SECTOR_SIZE);
    ret = add_disk(disk);
    if (ret)
        goto err_disk;
    pr_info("mem100_device: /dev/%s (100 MiB) loaded\n", MEM100_DISK_NAME);
    return 0;

err_disk:
    put_disk(disk);
err_tags:
    blk_mq_free_tag_set(&tag_set);
err_storage:
    vfree(storage);
    return ret;
}

static void __exit mem100_exit(void)
{
    del_gendisk(disk);
    put_disk(disk);
    blk_mq_free_tag_set(&tag_set);
    vfree(storage);
    pr_info("mem100_device: unloaded\n");
}

module_init(mem100_init);
module_exit(mem100_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Educational RAM block device");
