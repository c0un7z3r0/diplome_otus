#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include "mem100_device.h"

int main(void)
{
    const char *paths[] = {"/dev/xda1", "/dev/xda2", "/dev/xda3"};
    const off_t offsets[] = {0, 4096, MEM100_PART_BYTES - 4096};
    int fd[3] = {-1, -1, -1}, result = 1;
    unsigned char expected[4096], actual[4096];
    struct stat st[3];
    unsigned long long size;

    for (int i = 0; i < 3; i++) {
        fd[i] = open(paths[i], O_RDWR | O_EXCL);
        if (fd[i] < 0 || fstat(fd[i], &st[i]) || !S_ISBLK(st[i].st_mode) ||
            ioctl(fd[i], BLKGETSIZE64, &size) || size != MEM100_PART_BYTES) {
            fprintf(stderr, "Invalid partition: %s\n", paths[i]);
            goto out;
        }
        for (int j = 0; j < i; j++)
            if (st[i].st_rdev == st[j].st_rdev)
                goto out;
    }
    /* Write all partitions before reading any, to detect aliasing. */
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            memset(expected, 1 + i * 3 + j, sizeof(expected));
            if (pwrite(fd[i], expected, sizeof(expected), offsets[j]) != sizeof(expected))
                goto out;
        }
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
    result = 0;
out:
    for (int i = 0; i < 3; i++)
        if (fd[i] >= 0 && close(fd[i]))
            result = 1;
    if (result)
        fprintf(stderr, "Partition test failed\n");
    return result;
}
