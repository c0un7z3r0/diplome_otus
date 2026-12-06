/** @file mem3x100_device_ioctl.h
 * Shared kernel/userspace statistics ABI. Fixed-width fields preserve layout.
 */
#ifndef MEM3X100_DEVICE_IOCTL_H
#define MEM3X100_DEVICE_IOCTL_H
#include <linux/types.h>
#include <linux/ioctl.h>
/** Device-wide statistics; counters describe successful requests. */
struct mem3x100_stats {
    __u64 read_requests; /**< Completed read requests. */
    __u64 write_requests; /**< Completed write requests. */
    __u64 bytes_read; /**< Bytes transferred by successful reads. */
    __u64 bytes_written; /**< Bytes transferred by successful writes. */
    __u64 capacity_bytes; /**< Immutable total disk capacity, including reserved space. */
};
/** Copy the statistics snapshot to userspace. */
#define MEM3X100_GET_STATS _IOR('M', 1, struct mem3x100_stats)
/** Reset mutable counters; requires CAP_SYS_ADMIN. */
#define MEM3X100_RESET_STATS _IO('M', 2)
#endif
