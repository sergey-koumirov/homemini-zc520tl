#!/usr/bin/env python3
"""Catch the phone's preloader in the short moment it listens on USB at every start.

The preloader opens a serial port for well under a second and waits for the MediaTek start
sequence. If it gets it, it stays in download mode, with the phone's RAM already set up.
This script polls for the port as fast as it can and sends the sequence the moment it appears.
Nothing is written to the phone.

Usage: preloader-catch.py [seconds_to_wait]
Exit code 0: the preloader answered and is now waiting in download mode; its port is printed.
"""
import glob
import os
import sys
import time

import serial

START = ((0xA0, 0x5F), (0x0A, 0xF5), (0x50, 0xAF), (0x05, 0xFA))


def try_port(port):
    try:
        s = serial.Serial(port, 115200, timeout=0.05, write_timeout=0.2)
    except Exception:
        return False
    try:
        deadline = time.time() + 3
        i = 0
        while time.time() < deadline and i < len(START):
            tx, rx = START[i]
            s.write(bytes([tx]))
            got = s.read(1)
            if got == bytes([rx]):
                i += 1
            elif got and i == 0 and got[0] == tx:
                # already past the start sequence: echoing command loop
                return True
            else:
                i = 0
        return i == len(START)
    except Exception:
        return False
    finally:
        try:
            s.close()
        except Exception:
            pass


def kick_watchdog(port):
    """Warm-reset the phone from the preloader's command loop (WRITE32 to the watchdog registers).

    A start by the power button cannot be used for a long session: the phone drops off the bus
    a few seconds in. After this reset the phone starts again by itself, with no button involved.
    """
    import struct
    try:
        s = serial.Serial(port, 115200, timeout=0.5, write_timeout=0.5)
    except Exception:
        return False
    try:
        s.reset_input_buffer()
        for addr, value in ((0x10212000, 0x22000014), (0x10212014, 0x00001209)):
            for chunk in (b"\xd4", struct.pack(">I", addr), struct.pack(">I", 1)):
                s.write(chunk)
                s.read(len(chunk))
            s.read(2)
            s.write(struct.pack(">I", value))
            s.read(4)
            s.read(2)
        return True
    except Exception:
        return True  # the port vanishing mid-way is the reset happening
    finally:
        try:
            s.close()
        except Exception:
            pass


def in_boot_rom():
    try:
        import usb.core
        return usb.core.find(idVendor=0x0E8D, idProduct=0x0003) is not None
    except Exception:
        return False


def in_linux():
    """The phone's own Linux (USB id 18d1:d001, or 0525:a4aa on a mainline kernel) also shows a serial port, and its terminal echoes
    what it is sent, which looks like a preloader already past its start sequence."""
    try:
        import usb.core
        return (usb.core.find(idVendor=0x18D1, idProduct=0xD001) is not None
                or usb.core.find(idVendor=0x0525, idProduct=0xA4AA) is not None)
    except Exception:
        return False


def main():
    wait = float(sys.argv[1]) if len(sys.argv) > 1 else 600
    kick = os.environ.get("CATCH_KICK") == "1"
    kicked = False
    known = set(glob.glob("/dev/cu.usbmodem*"))
    print("ports ignored:", sorted(known), flush=True)
    deadline = time.time() + wait
    seen = 0
    while time.time() < deadline:
        current = set(glob.glob("/dev/cu.usbmodem*"))
        known &= current  # a port that went away counts as new when it comes back
        new = current - known
        if not new:
            time.sleep(0.003)
            continue
        for port in new:
            seen += 1
            if in_boot_rom():
                # Boot-ROM mode (0e8d:0003): do not answer it. Left alone, the boot ROM gives up
                # after a few seconds and starts the preloader, which is what we want.
                print("port %s is the boot ROM: leaving it alone" % port, flush=True)
                continue
            if in_linux():
                print("port %s is the phone's Linux: leaving it alone" % port, flush=True)
                continue
            t0 = time.time()
            ok = try_port(port)
            print("port %s appeared: %s (%.2f s)" % (port, "start sequence accepted" if ok else "no answer", time.time() - t0), flush=True)
            if ok and in_boot_rom():
                # boot-ROM mode (0e8d:0003) is useless here: the RAM is not set up there
                print("that is BOOT-ROM mode, not the preloader: restart the phone without any volume key", flush=True)
                ok = False
            if ok and kick and not kicked:
                kicked = True
                os.system('say "Release" >/dev/null 2>&1 &')
                print("first catch: asking the watchdog for a button-free restart", flush=True)
                kick_watchdog(port)
                t_end = time.time() + 5
                while port in set(glob.glob("/dev/cu.usbmodem*")) and time.time() < t_end:
                    time.sleep(0.005)
                if port in set(glob.glob("/dev/cu.usbmodem*")):
                    # the reset did not happen; the preloader is still holding, so use this session
                    print("no restart followed; using the first catch", flush=True)
                    print("CAUGHT %s" % port, flush=True)
                    return 0
                continue
            if ok:
                print("CAUGHT %s" % port, flush=True)
                return 0
        # this port did not answer: ignore it until it goes away
        known |= new
    print("gave up; ports seen: %d" % seen, flush=True)
    return 1


if __name__ == "__main__":
    sys.exit(main())
