#!/bin/sh
# Mainline probe: a root shell on the serial port of the kernel's built-in g_cdc gadget
# (USB id 0525:a4aa, network plus serial). Replaces the 3.18 hook, which drives android_usb.
# The hook does not return, so the start stops here, in the initramfs, with this one shell:
# two shells on one port swallow each other's input.
i=0
while [ ! -c /dev/ttyGS0 ] && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
while [ -c /dev/ttyGS0 ]; do
	setsid sh -c 'exec sh -i </dev/ttyGS0 >/dev/ttyGS0 2>&1'
	sleep 1
done
