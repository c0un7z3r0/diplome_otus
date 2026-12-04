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

At this stage the module only logs initialization and cleanup.
