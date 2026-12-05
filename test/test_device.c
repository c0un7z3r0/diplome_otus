#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/ioctl.h>
#include <linux/fs.h>
#include "mem100_device.h"

int main(int argc, char **argv)
{
    unsigned char expected[4096], actual[4096];
    unsigned long long capacity;
    struct stat st, sys_st;
    int fd, result = 1;
    const char *path = argc == 2 ? argv[1] : "/dev/xda";
    const off_t offsets[] = {0, 4096, MEM100_CAPACITY_BYTES - 4096};

    if (argc > 2 || stat("/dev/xda", &sys_st) || !S_ISBLK(sys_st.st_mode)) {
        fprintf(stderr, "Expected loaded /dev/xda\n");
        return 1;
    }
    fd = open(path, O_RDWR | O_EXCL);
    if (fd < 0) {
        perror("open");
        return 1;
    }
    if (fstat(fd, &st) || !S_ISBLK(st.st_mode) || st.st_rdev != sys_st.st_rdev ||
        ioctl(fd, BLKGETSIZE64, &capacity) || capacity != MEM100_CAPACITY_BYTES) {
        fprintf(stderr, "Unexpected device or capacity\n");
        goto out;
    }
    for (size_t n = 0; n < sizeof(offsets) / sizeof(offsets[0]); n++) {
        for (size_t i = 0; i < sizeof(expected); i++)
            expected[i] = (unsigned char)(i * 17 + n * 31);
        if (pwrite(fd, expected, sizeof(expected), offsets[n]) != sizeof(expected) ||
            fsync(fd) || ioctl(fd, BLKFLSBUF) ||
            pread(fd, actual, sizeof(actual), offsets[n]) != sizeof(actual)) {
            perror("I/O or flush");
            goto out;
        }
        if (memcmp(expected, actual, sizeof(expected))) {
            fprintf(stderr, "Data mismatch at %lld\n", (long long)offsets[n]);
            goto out;
        }
        printf("PASS: offset %lld\n", (long long)offsets[n]);
    }
    result = 0;
out:
    if (close(fd)) {
        perror("close");
        result = 1;
    }
    return result;
}
