/** @file test_device.c
 * Destructive partition I/O and statistics integration test.
 * Run only against the dedicated RAM disk with no mounted partitions.
 */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include "mem3x100_device.h"
#include "mem3x100_device_ioctl.h"

/**
 * @brief Verify partition geometry, isolation and statistics interfaces.
 * @return 0 on success, 1 on failure.
 * @warning Test patterns overwrite partition data.
 */
int main(void)
{
    const char *paths[] = {"/dev/xda1", "/dev/xda2", "/dev/xda3"};
    const off_t offsets[] = {0, 4096, MEM3X100_PART_BYTES - 4096};
    int fd[3] = {-1, -1, -1}, result = 1;
    unsigned char expected[4096], actual[4096];
    struct stat st[3];
    unsigned long long size;

    for (int i = 0; i < 3; i++) {
        fd[i] = open(paths[i], O_RDWR | O_EXCL);
        if (fd[i] < 0 || fstat(fd[i], &st[i]) || !S_ISBLK(st[i].st_mode) ||
            ioctl(fd[i], BLKGETSIZE64, &size) || size != MEM3X100_PART_BYTES) {
            fprintf(stderr, "Invalid partition: %s\n", paths[i]);
            goto out;
        }
        for (int j = 0; j < i; j++)
            if (st[i].st_rdev == st[j].st_rdev)
                goto out;
    }
    if (ioctl(fd[0], MEM3X100_RESET_STATS)) {
        perror("reset stats");
        goto out;
    }
    /* Write all partitions before reading any, to detect aliasing. */
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            memset(expected, 1 + i * 3 + j, sizeof(expected));
            if (pwrite(fd[i], expected, sizeof(expected), offsets[j]) != sizeof(expected))
                goto out;
        }
        /* Force writeback and invalidate cached data before read verification. */
        if (fsync(fd[i]) || ioctl(fd[i], BLKFLSBUF))
            goto out;
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            memset(expected, 1 + i * 3 + j, sizeof(expected));
            if (pread(fd[i], actual, sizeof(actual), offsets[j]) != sizeof(actual) ||
                memcmp(expected, actual, sizeof(actual)))
                goto out;
        }
        printf("PASS: %s read/write and isolation\n", paths[i]);
    }
    {
        struct mem3x100_stats stats;
        unsigned long long capacity, reads, writes, bytes_read, bytes_written;
        FILE *f;

        if (ioctl(fd[0], MEM3X100_GET_STATS, &stats) ||
            !stats.read_requests || !stats.write_requests ||
            stats.bytes_read < 9 * sizeof(actual) ||
            stats.bytes_written < 9 * sizeof(expected) ||
            stats.capacity_bytes != MEM3X100_CAPACITY_BYTES)
            goto out;
        f = fopen(MEM3X100_PROC_PATH, "r");
        if (!f)
            goto out;
        int count = fscanf(f, "capacity_bytes: %llu\nread_requests: %llu\nwrite_requests: %llu\nbytes_read: %llu\nbytes_written: %llu",
                           &capacity, &reads, &writes, &bytes_read, &bytes_written);
        fclose(f);
        if (count != 5 || capacity != MEM3X100_CAPACITY_BYTES ||
            reads < stats.read_requests || writes < stats.write_requests ||
            bytes_read < stats.bytes_read || bytes_written < stats.bytes_written)
            goto out;
        /* Separate snapshots may grow due to concurrent I/O. */
        const char *attrs[] = {"capacity_bytes", "read_requests", "write_requests",
                               "bytes_read", "bytes_written", "partition_size_mib", "capacity_mib"};
        const unsigned long long minimum[] = {capacity, reads, writes, bytes_read, bytes_written, 100, 301};
        for (int i = 0; i < 7; i++) {
            char path[128];
            unsigned long long value;
            snprintf(path, sizeof(path), MEM3X100_SYSFS_PATH "/%s", attrs[i]);
            f = fopen(path, "r");
            if (!f)
                goto out;
            count = fscanf(f, "%llu", &value);
            fclose(f);
            if (count != 1 || ((i == 0 || i >= 5) ? value != minimum[i] : value < minimum[i]))
                goto out;
        }
        if (ioctl(fd[0], MEM3X100_RESET_STATS) || ioctl(fd[0], MEM3X100_GET_STATS, &stats) ||
            stats.read_requests || stats.write_requests || stats.bytes_read ||
            stats.bytes_written || stats.capacity_bytes != MEM3X100_CAPACITY_BYTES)
            goto out;
        puts("PASS: ioctl, procfs, sysfs and reset");
    }
    result = 0;
out:
    /* Close only descriptors acquired before a possible failure. */
    for (int i = 0; i < 3; i++)
        if (fd[i] >= 0 && close(fd[i]))
            result = 1;
    if (result)
        fprintf(stderr, "Partition test failed\n");
    return result;
}
