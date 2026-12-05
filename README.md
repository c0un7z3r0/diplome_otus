# mem100_device

Educational Linux kernel module, targeting Linux 6.8 and newer.
Use a disposable VM with matching kernel headers and a C compiler.

```sh
make
make load
sudo dmesg | tail
make unload
make clean
```

Use `make KDIR=/path/to/kernel/build` to build against other headers.
Only load a module built for the running kernel. Kbuild uses in-tree external
module output rather than MO=, for compatibility with Linux 6.8.

The module creates `/dev/xda`, a single volatile 100 MiB disk with no
partitions yet. The kernel exposes it in `/sys/block/xda` and `/proc/partitions`.
Custom ioctl, procfs and sysfs interfaces are deferred.

```sh
lsblk /dev/xda
sudo blockdev --getsize64 /dev/xda
```

Expected capacity: 104857600 bytes. Data is lost on unload.

## Userspace test

With the module loaded in a disposable VM, run `make check`.
The test overwrites three 4 KiB regions of `/dev/xda`, including the first
and last blocks. Do not run on a disk containing valuable data. Verify that
`/sys/block/xda` belongs to this module before running the test.
The test uses pwrite/pread, fsync and standard block ioctls (BLKGETSIZE64,
BLKFLSBUF); these are not custom driver ioctls. Cache invalidation requires root.
