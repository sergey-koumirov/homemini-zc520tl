#!/usr/bin/env python3
"""Run shell commands on the phone over its USB serial port and print what comes back.

Usage: serial-cmd.py [--login] [--sudo] [--wait SECONDS] 'command' ['command' ...]
  --login   log in first as user "user" with the password from tools/pmb/device-password.txt
  --sudo    give sudo the same password first, so that the commands may use "sudo" unprompted
  --wait    seconds of silence that end a command's output (default 2)

Each command is wrapped in start/end markers and re-sent until both come back: in the
initramfs two shells may listen on the port at once, and one of them swallows every other line.
The port is found by the phone's USB vendor id; set PHONE_PORT to name it by hand.
"""
import glob
import os
import re
import sys
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))


def find_port():
    """The phone's serial port: a USB serial device with the vendor id the phone uses under Linux
    (0x18d1 from the initramfs, 0x0525 from a mainline kernel's g_cdc) or MediaTek's (0x0e8d). PHONE_PORT overrides the search."""
    if os.environ.get("PHONE_PORT"):
        return os.environ["PHONE_PORT"]
    try:
        from serial.tools import list_ports
        for p in list_ports.comports():
            if p.vid in (0x18D1, 0x0E8D, 0x0525) and "usbmodem" in p.device:
                return p.device.replace("/dev/tty.", "/dev/cu.")
    except Exception:
        pass
    return None


class Phone:
    def __init__(self, port):
        self.s = serial.Serial(port, 115200, timeout=0.2)

    def read(self, quiet=1.0, limit=30, until=None):
        out = b""
        t_end = time.time() + limit
        last = time.time()
        while time.time() < t_end:
            chunk = self.s.read(4096)
            if chunk:
                # the shell's line editor asks the terminal where the cursor is; answer it
                if b"\x1b[6n" in chunk:
                    self.s.write(b"\x1b[1;1R")
                    chunk = chunk.replace(b"\x1b[6n", b"")
                out += chunk
                last = time.time()
                if until and until in out:
                    break
            elif time.time() - last > quiet:
                break
        return out.decode("utf-8", "replace")

    def _password(self):
        with open(os.path.join(HERE, "pmb", "device-password.txt")) as f:
            return f.read().strip().encode() + b"\n"

    def wake(self, login=False):
        """Press Enter, and log in as "user" if a login prompt answers. Returns what was shown."""
        self.s.write(b"\n")
        banner = self.read(1.0, 5)
        if login and "login:" in banner:
            self.s.write(b"user\n")
            self.read(1.0, 5)
            self.s.write(self._password())
            banner += self.read(1.5, 8)
        return banner

    def sudo(self):
        """Give sudo the password once; later "sudo -n" commands in this login then run unprompted."""
        self.s.write(b"sudo -S -v\n")
        self.read(1.0, 5)
        self.s.write(self._password())
        self.read(1.5, 8)

    def run(self, cmd, quiet=2.0, tries=4):
        for attempt in range(tries):
            tag = "M%d%d" % (os.getpid() % 1000, int(time.time() * 10) % 100000)
            # the markers are split in the command so that the echoed command line does not match
            line = "echo %s''S; %s; echo %s''E" % (tag, cmd, tag)
            self.s.write(line.encode() + b"\n")
            out = self.read(quiet, 90, until=(tag + "E").encode())
            m = re.search(re.escape(tag + "S") + r"\r?\n(.*?)" + re.escape(tag + "E"), out, re.S)
            if m:
                return m.group(1).rstrip()
            self.read(0.5, 3)
        return "(no answer after %d tries)\n%s" % (tries, out[-300:])


def main():
    args = sys.argv[1:]
    login = False
    sudo = False
    wait = 2.0
    while args and args[0].startswith("--"):
        if args[0] == "--login":
            login = True
            args = args[1:]
        elif args[0] == "--sudo":
            sudo = True
            args = args[1:]
        elif args[0] == "--wait":
            wait = float(args[1])
            args = args[2:]
        else:
            sys.exit("unknown option " + args[0])
    port = find_port()
    if not port:
        sys.exit("no phone serial port found")
    p = Phone(port)
    banner = p.wake(login)
    if sudo:
        p.sudo()
    print("[%s] %s" % (port, banner.strip()[-120:]))
    for cmd in args:
        print("$ " + cmd)
        print(p.run(cmd, wait))
    p.s.close()


if __name__ == "__main__":
    main()
