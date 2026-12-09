#!/bin/sh
# Watches the USB bus after a start of the phone: reports each change of what the phone shows there,
# and as soon as the Linux USB network (172.16.42.1) answers, tries SSH.
# Usage: watch-boot.sh [seconds]   (default 600)
here="$(cd "$(dirname "$0")" && pwd)"
py="$here/venv/bin/python"
limit="${1:-600}"
t=0
last=""
while [ "$t" -lt "$limit" ]; do
	usb=$("$py" -c "
import usb.core
out=[]
for d in usb.core.find(find_all=True):
    if d.idVendor in (0x0e8d, 0x18d1, 0x0bb4, 0x0b05):
        try: name = d.product
        except Exception: name = '?'
        out.append('%04x:%04x %s' % (d.idVendor, d.idProduct, name))
print('; '.join(out) or 'nothing')" 2>/dev/null)
	net=$(ifconfig 2>/dev/null | grep "inet 172.16.42" | awk '{print $2}' | head -1)
	now="usb=[$usb] net=${net:-none}"
	if [ "$now" != "$last" ]; then
		echo "t=${t}s $now"
		last="$now"
	fi
	if [ -n "$net" ] && ping -c 1 -t 2 172.16.42.1 >/dev/null 2>&1; then
		echo "t=${t}s phone answers ping on 172.16.42.1"
		ssh -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
			user@172.16.42.1 'echo SSH_OK; uname -a; cat /etc/os-release | head -3; uptime' 2>&1 | tail -8
		exit 0
	fi
	sleep 3
	t=$((t + 3))
done
echo "gave up after ${limit}s; last state: $last"
exit 1
