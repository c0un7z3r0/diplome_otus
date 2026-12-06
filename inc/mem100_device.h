/** @file mem100_device.h
 * Shared device names, interface paths and disk geometry.
 * Capacity includes the reserved alignment gap and all three partitions.
 */
#ifndef MEM100_DEVICE_H
#define MEM100_DEVICE_H

#define MEM100_DEVICE_NAME "mem100_device"
#define MEM100_PROC_PATH "/proc/" MEM100_DEVICE_NAME
#define MEM100_SYSFS_PATH "/sys/class/" MEM100_DEVICE_NAME
#define MEM100_MODULE_PATH "/sys/module/" MEM100_DEVICE_NAME

#define MEM100_DISK_NAME "xda"
#define MEM100_PART_BYTES (100ULL * 1024 * 1024)
/** Reserved prefix containing the MBR and alignment padding. */
#define MEM100_RESERVED_BYTES (1ULL * 1024 * 1024)
#define MEM100_CAPACITY_BYTES (MEM100_RESERVED_BYTES + 3 * MEM100_PART_BYTES)

#endif
