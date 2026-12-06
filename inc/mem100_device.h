/** @file mem3x100_device.h
 * Shared device names, interface paths and disk geometry.
 * Capacity includes the reserved alignment gap and all three partitions.
 */
#ifndef MEM3X100_DEVICE_H
#define MEM3X100_DEVICE_H

#define MEM3X100_DEVICE_NAME "mem3x100_device"
#define MEM3X100_PROC_PATH "/proc/" MEM3X100_DEVICE_NAME
#define MEM3X100_SYSFS_PATH "/sys/class/" MEM3X100_DEVICE_NAME
#define MEM3X100_MODULE_PATH "/sys/module/" MEM3X100_DEVICE_NAME

#define MEM3X100_DISK_NAME "xda"
#define MEM3X100_PART_BYTES (100ULL * 1024 * 1024)
/** Reserved prefix containing the MBR and alignment padding. */
#define MEM3X100_RESERVED_BYTES (1ULL * 1024 * 1024)
#define MEM3X100_CAPACITY_BYTES (MEM3X100_RESERVED_BYTES + 3 * MEM3X100_PART_BYTES)

#endif
