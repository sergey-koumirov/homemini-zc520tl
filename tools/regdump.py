#!/usr/bin/env python3
"""Prints hardware registers through /dev/mem, one 32-bit word a line: "address value".

Made for comparing two kernels on the same phone: dump under each, then diff.
Usage (on the phone, as root): regdump.py BASE:SIZE [BASE:SIZE ...]   (hexadecimal)
                               regdump.py -w ADDRESS VALUE            (writes one word)
Only blocks that are powered may be touched: a read from a switched-off block stops the phone.
"""
import mmap
import os
import struct
import sys

PAGE = 4096
if sys.argv[1:2] == ["-w"]:
    addr, value = int(sys.argv[2], 16), int(sys.argv[3], 16)
    fd = os.open("/dev/mem", os.O_RDWR | os.O_SYNC)
    m = mmap.mmap(fd, PAGE, mmap.MAP_SHARED, mmap.PROT_READ | mmap.PROT_WRITE, offset=addr & ~(PAGE - 1))
    struct.pack_into("<I", m, addr & (PAGE - 1), value)
    print("%08x %08x" % (addr, struct.unpack_from("<I", m, addr & (PAGE - 1))[0]))
    sys.exit(0)
fd = os.open("/dev/mem", os.O_RDONLY | os.O_SYNC)
for arg in sys.argv[1:]:
    base, size = (int(v, 16) for v in arg.split(":"))
    start = base & ~(PAGE - 1)
    m = mmap.mmap(fd, (base - start) + size + (-(base - start + size) % PAGE), mmap.MAP_SHARED,
                  mmap.PROT_READ, offset=start)
    for off in range(0, size, 4):
        print("%08x %08x" % (base + off, struct.unpack_from("<I", m, base - start + off)[0]))
    m.close()
