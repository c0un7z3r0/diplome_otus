# mem100_device

Linux 6.8+ educational RAM disk. Use a disposable VM.

Run `make`, `make load`, `lsblk /dev/xda`, `make check`, `make unload`.
The 301 MiB disk contains an MBR and three 100 MiB partitions, starting at
1, 101 and 201 MiB. Data is volatile. The kernel remaps partition I/O to disk LBAs.
Verify device ownership before destructive tests; never mount the disk during tests.
The test writes distinct patterns to all three partitions before reading them back, checking isolation and boundary offsets.
Use `make KDIR=/path/to/headers` for alternate build headers.

Custom ioctl: MEM100_GET_STATS returns global successful read/write request counts; MEM100_RESET_STATS resets both (CAP_SYS_ADMIN required). See inc/mem100_device_ioctl.h.
