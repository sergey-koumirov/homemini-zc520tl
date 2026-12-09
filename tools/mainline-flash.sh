#!/bin/sh
# Writes a 7.0 boot image from the running 7.0 system (reached over the cable) and restarts.
# If the phone does not answer afterwards, the known-good image is written back through the
# catcher, with nobody touching the phone: a kernel that dies at start restarts in a loop, and
# every restart passes the preloader.
# Usage: mainline-flash.sh IMAGE [GOOD-IMAGE, default backup/mainline/boot-mainline-good.img]
cd "$(dirname "$0")/.." || exit 1
img="$1"; good="${2:-backup/mainline/boot-mainline-good.img}"; P="${PHONE:-user@172.16.42.1}"
[ -f "$img" ] && [ -f "$good" ] || { echo "usage: $0 IMAGE [GOOD-IMAGE]"; exit 1; }
C="-o BatchMode=yes -o ConnectTimeout=5"
# asked over Wi-Fi too: a locked Mac gives a restarted phone no cable network (docs/GUIDE.md, section 8)
wifi=$(ssh $C "$P" "ip -4 -o addr show wlan0 2>/dev/null | sed -n 's/.*inet \\([0-9.]*\\).*/\\1/p'")
by_cable() { ssh $C "$P" true 2>/dev/null; }
by_wifi() { [ -n "$wifi" ] && ssh $C -o StrictHostKeyChecking=accept-new "${P%@*}@$wifi" true 2>/dev/null; }
answers() { by_cable || by_wifi; }
size=$(stat -f %z "$img")
scp -o BatchMode=yes -q "$img" "$P:/tmp/probe.img" || exit 1
ssh -o BatchMode=yes "$P" "sudo -S -p '' sh -c 'dd if=/tmp/probe.img of=/dev/mmcblk0p7 bs=1M conv=fsync 2>/dev/null; sync; cmp -n $size /tmp/probe.img /dev/mmcblk0p7 && echo WRITTEN && (sleep 1; reboot) >/dev/null 2>&1 &'" < tools/pmb/device-password.txt | grep -q WRITTEN || { echo "write failed"; exit 1; }
# waits by the clock: with the cable's network gone, ssh and ping fail at once
wait_for() { end=$(( $(date +%s) + $2 )); until [ "$1" = up ] && answers || { [ "$1" = down ] && ! answers; }; do [ "$(date +%s)" -ge $end ] && return 1; sleep 3; done; }
wait_for down 60
if ! wait_for up 150; then
	echo "no answer: writing $good back"
	ioreg -p IOUSB -l -w 0 | grep -q '"idProduct" = 53249' && echo "the phone's Linux is on USB all the same: it can be caught only at a restart; its serial port may answer"
	CATCH_WAIT=300 sh tools/mtk-run.sh "w boot $PWD/$good;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209" mtk-restore-boot 2>&1 | grep -q "^Wrote" || { echo "NOT RESTORED: the catcher wrote nothing"; exit 3; }
	wait_for up 150 || { echo "restored image does not answer either"; exit 3; }
	echo "RESTORED: the log of the failed start is in /sys/fs/pstore on the phone"
	exit 2
fi
# Wi-Fi may answer some seconds before the cable's network is there
if by_cable || { sleep 15; by_cable; }; then how="$P"; note=""; else how="${P%@*}@$wifi"; note=" over Wi-Fi only, the cable's network did not come up"; fi
echo "UP$note: $(ssh $C "$how" 'uname -r; cut -d" " -f1 /proc/uptime' | tr '\n' ' ')"
