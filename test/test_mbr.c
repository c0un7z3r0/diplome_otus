/** @file test_mbr.c
 * Direct-I/O integration test for the configurable MBR protection policy.
 * Run only against the dedicated RAM disk with no mounted partitions.
 */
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
#include "mem3x100_device.h"
#include "mem3x100_device_ioctl.h"

/**
 * @brief Read the immutable load-time protection policy from sysfs.
 * @return 1 if enabled, 0 if disabled, or -1 on error.
 */
static int protection_mode(void)
{
    FILE *f = fopen(MEM3X100_MODULE_PATH "/parameters/protect_mbr", "r");
    int c;

    if (!f)
        return -1;
    c = fgetc(f);
    fclose(f);
    return c == 'Y' ? 1 : c == 'N' ? 0 : -1;
}

/**
 * @brief Verify a writable block and attempt to restore its original contents.
 * @param fd Direct-I/O disk descriptor.
 * @param offset Byte offset of the aligned 4096-byte block.
 * @param original Saved block contents.
 * @param pattern Aligned test pattern buffer.
 * @param after Aligned readback buffer.
 * @return 0 if verification and restoration succeed, otherwise -1.
 * @note Restoration is attempted even after a failed write or comparison.
 */
static int verify_writable(int fd, off_t offset, const unsigned char *original,
                           unsigned char *pattern, unsigned char *after)
{
    int ok = pwrite(fd, pattern, 4096, offset) == 4096 &&
             pread(fd, after, 4096, offset) == 4096 &&
             memcmp(pattern, after, 4096) == 0;
    if (pwrite(fd, original, 4096, offset) != 4096 ||
        pread(fd, after, 4096, offset) != 4096 ||
        memcmp(original, after, 4096)) {
        fprintf(stderr, "Restoration failed at offset %lld\n", (long long)offset);
        return -1;
    }
    return ok ? 0 : -1;
}

/**
 * @brief Exercise the active protection mode and the first writable block.
 * @return 0 on success, 1 on failure.
 * @warning Restoration is best-effort; use only the disposable RAM disk.
 */
int main(void)
{
    int fd = -1, rc = 1, mode = protection_mode();
    unsigned char *before = NULL, *after = NULL, *pattern = NULL;
    unsigned long long size;
    struct stat st;
    struct mem3x100_stats initial, final;
    const size_t span = MEM3X100_RESERVED_BYTES + 4096;
    const off_t offsets[] = {0, 4096, MEM3X100_RESERVED_BYTES - 4096};
    const size_t lengths[] = {4096, 4096, 4096};

    if (mode < 0) {
        fprintf(stderr, "Cannot determine MBR protection mode\n");
        return 1;
    }
    fd = open("/dev/" MEM3X100_DISK_NAME, O_RDWR | O_EXCL | O_DIRECT);
    if (fd < 0 || fstat(fd, &st) || !S_ISBLK(st.st_mode) ||
        ioctl(fd, BLKGETSIZE64, &size) || size != MEM3X100_CAPACITY_BYTES ||
        ioctl(fd, MEM3X100_GET_STATS, &initial))
        goto out;
    /* O_DIRECT requires aligned buffers; offsets and lengths are aligned too. */
    if (posix_memalign((void **)&before, 4096, span) ||
        posix_memalign((void **)&after, 4096, span) ||
        posix_memalign((void **)&pattern, 4096, 8192))
        goto out;
    if (pread(fd, before, span, 0) != (ssize_t)span ||
        before[510] != 0x55 || before[511] != 0xaa)
        goto out;
    memset(pattern, 0xa5, 8192);
    if (!mode) {
        /* Keep the partition entries intact while proving sector 0 is writable. */
        memcpy(pattern, before, 4096);
        pattern[0] ^= 0xff;
        if (verify_writable(fd, 0, before, pattern, after))
            goto out;
        memset(pattern, 0xa5, 4096);
        if (verify_writable(fd, MEM3X100_RESERVED_BYTES - 4096,
                            before + MEM3X100_RESERVED_BYTES - 4096, pattern, after) ||
            verify_writable(fd, MEM3X100_RESERVED_BYTES,
                            before + MEM3X100_RESERVED_BYTES, pattern, after) ||
            pread(fd, after, span, 0) != (ssize_t)span ||
            memcmp(before, after, span) ||
            ioctl(fd, MEM3X100_GET_STATS, &final) ||
            final.bytes_written - initial.bytes_written < 6 * 4096 ||
            final.write_requests <= initial.write_requests)
            goto out;
        puts("PASS: protection disabled, writes accepted and original data restored");
        rc = 0;
        goto out;
    }
    /* Protected writes must fail without changing storage or write counters. */
    for (size_t i = 0; i < sizeof(offsets)/sizeof(offsets[0]); i++) {
        errno = 0;
        if (pwrite(fd, pattern, lengths[i], offsets[i]) != -1 || errno != EIO) {
            fprintf(stderr, "Expected EIO at offset %lld\n", (long long)offsets[i]);
            goto out;
        }
    }
    if (pread(fd, after, span, 0) != (ssize_t)span || memcmp(before, after, span) ||
        ioctl(fd, MEM3X100_GET_STATS, &final) ||
        final.write_requests != initial.write_requests ||
        final.bytes_written != initial.bytes_written)
        goto out;
    /* The first writable block must still accept writes. Restore its contents. */
    if (verify_writable(fd, MEM3X100_RESERVED_BYTES,
                        before + MEM3X100_RESERVED_BYTES, pattern, after))
        goto out;
    puts("PASS: MBR, reserved region and writable boundary");
    rc = 0;
out:
    if (fd >= 0) close(fd);
    free(before); free(after); free(pattern);
    if (rc) fprintf(stderr, "MBR protection test failed\n");
    return rc;
}
