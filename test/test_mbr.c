#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/fs.h>
#include "mem100_device.h"
#include "mem100_device_ioctl.h"

int main(void)
{
    int fd = -1, rc = 1;
    unsigned char *before = NULL, *after = NULL, *pattern = NULL;
    unsigned long long size;
    struct stat st;
    struct mem100_stats initial, final;
    const size_t span = MEM100_RESERVED_BYTES + 4096;
    const off_t offsets[] = {0, 4096, MEM100_RESERVED_BYTES - 4096,
                             MEM100_RESERVED_BYTES - 4096};
    const size_t lengths[] = {4096, 4096, 4096, 8192};

    fd = open("/dev/" MEM100_DISK_NAME, O_RDWR | O_EXCL | O_DIRECT);
    if (fd < 0 || fstat(fd, &st) || !S_ISBLK(st.st_mode) ||
        ioctl(fd, BLKGETSIZE64, &size) || size != MEM100_CAPACITY_BYTES ||
        ioctl(fd, MEM100_GET_STATS, &initial))
        goto out;
    if (posix_memalign((void **)&before, 4096, span) ||
        posix_memalign((void **)&after, 4096, span) ||
        posix_memalign((void **)&pattern, 4096, 8192))
        goto out;
    if (pread(fd, before, span, 0) != (ssize_t)span ||
        before[510] != 0x55 || before[511] != 0xaa)
        goto out;
    memset(pattern, 0xa5, 8192);
    for (size_t i = 0; i < sizeof(offsets)/sizeof(offsets[0]); i++) {
        errno = 0;
        if (pwrite(fd, pattern, lengths[i], offsets[i]) != -1 || errno != EIO) {
            fprintf(stderr, "Expected EIO at offset %lld\n", (long long)offsets[i]);
            goto out;
        }
    }
    if (pread(fd, after, span, 0) != (ssize_t)span || memcmp(before, after, span) ||
        ioctl(fd, MEM100_GET_STATS, &final) ||
        final.write_requests != initial.write_requests ||
        final.bytes_written != initial.bytes_written)
        goto out;
    /* The first writable block must still accept writes. Restore its contents. */
    if (pwrite(fd, pattern, 4096, MEM100_RESERVED_BYTES) != 4096 ||
        pread(fd, after, 4096, MEM100_RESERVED_BYTES) != 4096 ||
        memcmp(pattern, after, 4096) ||
        pwrite(fd, before + MEM100_RESERVED_BYTES, 4096, MEM100_RESERVED_BYTES) != 4096)
        goto out;
    puts("PASS: MBR, reserved region, crossing request and writable boundary");
    rc = 0;
out:
    if (fd >= 0) close(fd);
    free(before); free(after); free(pattern);
    if (rc) fprintf(stderr, "MBR protection test failed\n");
    return rc;
}
