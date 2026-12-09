#!/bin/sh

# 3.18 display driver: framebuffer virtual size, panning (as on the other MT6735 3.18 ports) and
# backlight. Kernel 7.0 shows the bootloader's picture as it is and has none of the three.
if [ -d /sys/class/leds/lcd-backlight ]; then
	echo 736,2560 > /sys/class/graphics/fb0/virtual_size
	echo 0,1280 > /sys/class/graphics/fb0/pan
	echo 162 > /sys/class/leds/lcd-backlight/brightness
fi

# HomeMini: add a serial port (CDC ACM) next to the RNDIS network on the USB port.
# macOS cannot use RNDIS but does see the serial port as /dev/cu.usbmodem*.
# The installed system puts a login prompt on it (service homemini-usb-serial).
u=/sys/class/android_usb/android0
if [ -d "$u" ]; then
	echo 0 > $u/enable
	echo 1 > $u/f_acm/instances
	echo rndis,acm > $u/functions
	echo 1 > $u/enable
fi
