#!/usr/bin/env python3
"""Make an Android boot image (header version 0) from a kernel, a device tree and an initramfs,
taking load addresses, page size and command line from an existing boot image of the phone.

Usage: mkboot.py TEMPLATE.img KERNEL DTB RAMDISK OUT.img [word ...] [-word ...]
Plain words are appended to the template's command line; words given with a leading "-" are removed from it.
A single argument "cmdline=..." replaces the command line altogether. This phone's bootloader
hands the kernel only about the first 100 characters of it, so it has to stay short.
A word "kaddr=0x..." replaces the kernel's load address in the header.
The device tree is appended to the kernel, which is how this phone's bootloader expects it.
"""
import hashlib
import struct
import sys


def pad(b, page):
    return b + b"\0" * (-len(b) % page)


def main():
    tmpl, kernel, dtb, ramdisk, out = sys.argv[1:6]
    words = [w for w in sys.argv[6:] if not w.startswith("kaddr=")]
    new_kaddr = [int(w[6:], 0) for w in sys.argv[6:] if w.startswith("kaddr=")]
    extra = " ".join(w for w in words if not w.startswith("-"))
    drop = {w[1:] for w in words if w.startswith("-")}
    h = bytearray(open(tmpl, "rb").read(1632))
    assert h[:8] == b"ANDROID!", "template is not an Android boot image"
    (ksz, kaddr, rsz, raddr, ssz, saddr, tags, page, hver) = struct.unpack_from("<9I", h, 8)
    assert hver == 0 and ssz == 0, "only header version 0 without a second stage is handled"
    k = open(kernel, "rb").read() + open(dtb, "rb").read()
    r = open(ramdisk, "rb").read()
    cmdline = " ".join(w for w in h[64:576].rstrip(b"\0").decode().split() if w not in drop)
    if extra.startswith("cmdline="):
        cmdline = extra[len("cmdline="):]
    elif extra:
        cmdline += " " + extra
    if len(cmdline) > 100:
        print("warning: command line is %d characters; the bootloader drops what is beyond about 100" % len(cmdline))
    assert len(cmdline) < 512, "command line too long"
    struct.pack_into("<I", h, 8, len(k))
    if new_kaddr:
        kaddr = new_kaddr[0]
        struct.pack_into("<I", h, 12, kaddr)
    struct.pack_into("<I", h, 16, len(r))
    h[64:576] = cmdline.encode().ljust(512, b"\0")
    sha = hashlib.sha1()
    for part in (k, r, b""):
        sha.update(part)
        sha.update(struct.pack("<I", len(part)))
    h[576:608] = sha.digest().ljust(32, b"\0")
    img = pad(bytes(h), page) + pad(k, page) + pad(r, page)
    open(out, "wb").write(img)
    print("kernel+dtb %d, ramdisk %d, image %d bytes" % (len(k), len(r), len(img)))
    print("kernel at 0x%08x, ramdisk at 0x%08x, tags at 0x%08x, page %d" % (kaddr, raddr, tags, page))
    print("cmdline:", cmdline)


if __name__ == "__main__":
    main()
