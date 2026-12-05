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
