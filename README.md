# mem100_device

Linux 6.8+ educational RAM disk. Use a disposable VM.

Run `make`, `make load`, `lsblk /dev/xda`, `make check`, `make unload`.
The 301 MiB disk contains an MBR and three 100 MiB partitions, starting at
1, 101 and 201 MiB. Data is volatile. The kernel remaps partition I/O to disk LBAs.
Verify device ownership before destructive tests; never mount the disk during tests.
The test writes distinct patterns to all three partitions before reading them back, checking isolation and boundary offsets.
Use `make KDIR=/path/to/headers` for alternate build headers.

Custom ioctl: MEM100_GET_STATS returns global successful read/write request counts; MEM100_RESET_STATS resets both (CAP_SYS_ADMIN required). See inc/mem100_device_ioctl.h.

Read global counters and capacity with `cat /proc/my_device`.

Read class attributes in `/sys/class/my_device/{read_requests,write_requests,capacity_bytes}`.

`make check` also tests custom ioctl, counter reset, procfs and sysfs. Run without concurrent disk users.

## Build and usage

Install matching kernel headers, make and a C compiler. `make module` builds
only the kernel module; `make test` builds the userspace executable.
`make load` inserts the module; `make unload` removes it; `make clean` removes
build outputs. On 6.8 the external module is built in the source tree, not MO=.
The test binary is build/test_device.

```sh
make
make load
lsblk -b /dev/xda
cat /proc/partitions
cat /proc/my_device
cat /sys/class/my_device/{capacity_bytes,read_requests,write_requests}
make check
make unload
make clean
```

Expected partition size: 104857600 bytes each; disk: 315621376 bytes.
The MBR is initialized before add_disk; partition scanning is performed by Linux.
The kernel translates partition-relative requests to absolute sectors before
queue_rq. The driver validates request bounds and copies segments to/from
vzalloc-backed storage under a spinlock. Read/write system calls use the
standard block layer; there are no character-device read/write callbacks.
Linux 6.8 uses the two-argument blk_mq_alloc_disk; 6.9+ uses three arguments.
This replaces the obsolete alloc_disk/make_request_fn interfaces in the assignment.

### Manual read/write (destructive, disposable VM only)

Verify xda belongs to the loaded module and partitions are unmounted.

```sh
printf 'mem100 demo' | sudo dd of=/dev/xda1 bs=512 conv=sync,fsync status=none
sudo dd if=/dev/xda1 bs=512 count=1 status=none | hexdump -C
```

### Custom ioctl

Include `mem100_device_ioctl.h` in a userspace C program. With an open
partition fd, call `ioctl(fd, MEM100_GET_STATS, &stats)` where stats is
`struct mem100_stats`, or `ioctl(fd, MEM100_RESET_STATS)` as root.
Both counters are global, count successful block requests (not syscalls),
and include kernel partition scanning. Reset does not erase disk data.
The procfs and sysfs interfaces are read-only; each read takes a snapshot.

### Limitations

RAM contents vanish on unload. No discard or persistent backing store.
Tests overwrite partition contents and require root for cache invalidation.
Do not use on a production host or with mounted partitions.
