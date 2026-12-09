#!/usr/bin/env python3
"""Dump the phone's preloader over the boot-ROM serial port, without root and without an exploit.

The boot ROM of this phone is unprotected, so mtkclient's small dump payload is uploaded to the
on-chip SRAM with the plain SEND_DA / JUMP_DA commands. The payload looks for the preloader image
that the boot ROM left in SRAM, sends it back and returns to the boot ROM's command loop.
Only RAM is touched; nothing is written to flash.

Works both on a fresh boot-ROM session and on one that already did its start sequence.
Usage: brom-dump-preloader.py /dev/cu.usbmodemXXXX out_dir
"""
import os
import struct
import sys
import time

import serial

# MT6735/MT6737 (hw code 0x321), from mtkclient/config/brom_config.py
WATCHDOG = 0x10212000
# inside the SRAM, but outside both the preloader image and the window the payload searches
LOAD_ADDR = 0x230000
SIG_LEN = 0x100
PAYLOAD = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                       "mtkclient", "mtkclient", "payloads", "generic_preloader_dump_payload.bin")


def main():
    port, outdir = sys.argv[1], sys.argv[2]
    s = serial.Serial(port, 115200, timeout=3)

    def echo(data):
        s.write(data)
        return s.read(len(data)) == data

    def word():
        return struct.unpack(">H", s.read(2))[0]

    s.reset_input_buffer()
    s.write(b"\xa0")
    first = s.read(1)
    if first == b"\x5f":
        for tx, rx in ((b"\x0a", b"\xf5"), (b"\x50", b"\xaf"), (b"\x05", b"\xfa")):
            s.write(tx)
            if s.read(1) != rx:
                sys.exit("handshake broke off")
        print("fresh handshake done")
    else:
        print("no handshake reply (%r); assuming command loop" % first)
        time.sleep(0.3)
        s.reset_input_buffer()

    if not echo(b"\xfd"):  # GET_HW_CODE
        sys.exit("boot ROM does not echo commands")
    print("hw code:", s.read(4).hex())

    payload = bytearray(open(PAYLOAD, "rb").read())
    if struct.unpack("<I", payload[-4:])[0] == 0x10007000:
        payload[-4:] = struct.pack("<I", WATCHDOG)
    while len(payload) % 4:
        payload.append(0)
    data = bytes(payload) + b"\x00" * SIG_LEN
    checksum = 0
    for (w,) in struct.iter_unpack("<H", data):
        checksum ^= w

    # SEND_DA
    if not (echo(b"\xd7") and echo(struct.pack(">I", LOAD_ADDR)) and echo(struct.pack(">I", len(data)))
            and echo(struct.pack(">I", SIG_LEN))):
        sys.exit("SEND_DA not echoed")
    status = word()
    if status > 0xFF:
        sys.exit("SEND_DA refused, status %#x" % status)
    for pos in range(0, len(data), 0x400):
        s.write(data[pos:pos + 0x400])
    time.sleep(0.15)
    got_sum, status = word(), word()
    print("upload: checksum %#x (mine %#x), status %#x" % (got_sum, checksum, status))
    if status > 0xFF:
        sys.exit("upload failed")

    # JUMP_DA
    if not echo(b"\xd5"):
        sys.exit("JUMP_DA not echoed")
    s.write(struct.pack(">I", LOAD_ADDR))
    back = s.read(4)
    status = word()
    print("jump: addr echo %s, status %#x" % (back.hex(), status))
    if status > 0xFF:
        sys.exit("jump refused")

    ack = s.read(4)
    print("payload ack:", ack.hex())
    if ack != b"\xc1\xc2\xc3\xc4":
        sys.exit("payload did not answer as expected")
    length = struct.unpack("<I", s.read(4))[0]
    print("preloader length reported: %#x" % length)
    if length == 0:
        sys.exit("the payload found no preloader image in SRAM")
    if length > 0x80000:
        sys.exit("implausible length, not reading")
    s.timeout = 20
    image = s.read(length)
    if len(image) != length:
        sys.exit("short read: %d of %d bytes" % (len(image), length))
    with open(os.path.join(outdir, "preloader_dump.bin"), "wb") as f:
        f.write(image)
    info = image.find(b"MTK_BLOADER_INFO")
    name = image[info + 0x1B:info + 0x1B + 0x30].split(b"\x00")[0].decode("ascii", "replace") if info >= 0 else None
    print("saved %d bytes; MTK_BLOADER_INFO at %s; name %r" % (length, hex(info) if info >= 0 else None, name))


if __name__ == "__main__":
    main()
