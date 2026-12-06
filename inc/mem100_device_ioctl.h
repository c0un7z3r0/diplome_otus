#ifndef MEM100_DEVICE_IOCTL_H
#define MEM100_DEVICE_IOCTL_H
#include <linux/types.h>
#include <linux/ioctl.h>
struct mem100_stats_v1 {
    __u64 read_requests;
    __u64 write_requests;
};
struct mem100_stats {
    __u64 read_requests;
    __u64 write_requests;
    __u64 bytes_read;
    __u64 bytes_written;
    __u64 capacity_bytes;
};
#define MEM100_GET_STATS_V1 _IOR('M', 1, struct mem100_stats_v1)
#define MEM100_GET_STATS _IOR('M', 1, struct mem100_stats)
#define MEM100_RESET_STATS _IO('M', 2)
#endif
