// SPDX-License-Identifier: GPL-2.0
#include <linux/init.h>
#include <linux/module.h>

static int __init mem100_init(void)
{
    pr_info("mem100_device: loaded\n");
    return 0;
}

static void __exit mem100_exit(void)
{
    pr_info("mem100_device: unloaded\n");
}

module_init(mem100_init);
module_exit(mem100_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Educational RAM block device");
