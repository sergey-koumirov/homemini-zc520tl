#!/usr/bin/env python3
"""Join a Wi-Fi network from the phone.

Asks for the network name and its passphrase here, on the computer, and hands them to
NetworkManager on the phone over the USB serial port. The passphrase is not shown, not
logged and not kept on the computer; on the phone NetworkManager stores it readable by root only.

Usage: wifi-join.py
"""
import getpass
import importlib.util
import os
import shlex
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("serial_cmd", os.path.join(HERE, "serial-cmd.py"))
serial_cmd = importlib.util.module_from_spec(spec)
spec.loader.exec_module(serial_cmd)


def main():
    port = serial_cmd.find_port()
    if not port:
        sys.exit("no phone serial port found")
    ssid = input("Network name: ").strip()
    secret = getpass.getpass("Passphrase (not shown): ")
    if not ssid or not secret:
        sys.exit("both are needed")
    p = serial_cmd.Phone(port)
    p.wake(login=True)
    p.sudo()
    print("joining, up to a minute ...")
    out = p.run("sudo -n nmcli --wait 45 dev wifi connect %s password %s 2>&1 | tail -2"
                % (shlex.quote(ssid), shlex.quote(secret)), quiet=50, tries=1)
    print(out.replace(secret, "***"))
    print(p.run("ip -4 -br addr show wlan0", quiet=3))
    p.s.close()


if __name__ == "__main__":
    main()
