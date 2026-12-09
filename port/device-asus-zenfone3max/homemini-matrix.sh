#!/bin/sh
# The phone's own screen, on virtual terminal 8: falling symbols, or the battery readings.
exec < /dev/tty8 > /dev/tty8 2>&1
setfont -C /dev/tty8 /usr/share/consolefonts/ter-132b.psf.gz
# no screen blanking, and wake the screen if it is blanked already
printf '\033[9;0]\033[13]'
chvt 8
# on the new kernel, which can measure the battery: its voltage and temperature in big digits
if [ -d /sys/class/power_supply/mt6328-battery ]; then
	exec python3 /usr/libexec/homemini-status
fi
TERM=linux exec cmatrix -b
