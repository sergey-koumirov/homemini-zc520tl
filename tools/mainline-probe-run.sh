#!/bin/sh
# One test cycle of a mainline boot image on the phone, starting from the running 3.18 system:
# write the image to the boot partition, restart, watch for the new kernel's USB gadget.
# If it does not appear, write the 3.18 boot image back through the catcher and fetch the
# console log the test kernel left in the crash-log area.
# Usage: PHONE=user@address mainline-probe-run.sh IMAGE-NAME    (file in backup/mainline/)
cd "$(dirname "$0")/.." || exit 1
# PHONE=user@address names the phone as it is reached under 3.18 (on Wi-Fi)
H="${PHONE:?set PHONE=user@address}"; A="${H#*@}"; M=backup/mainline; img="$1"; py=tools/venv/bin/python
usbids() { $py -c "
import usb.core
print(' '.join('%04x:%04x'%(d.idVendor,d.idProduct) for d in usb.core.find(find_all=True) if d.idVendor in (0x0e8d,0x18d1,0x0525)) or '-')"; }
scp -q -o BatchMode=yes "$M/$img" $H:/tmp/probe.img || exit 1
ssh -o BatchMode=yes $H "sudo -S -p '' sh -c 'dd if=/tmp/probe.img of=/dev/mmcblk0p7 bs=1M conv=fsync 2>/dev/null; sync; cmp -n \$(stat -c %s /tmp/probe.img) /tmp/probe.img /dev/mmcblk0p7 && echo WRITTEN; (sleep 1; reboot) >/dev/null 2>&1 &'" < tools/pmb/device-password.txt 2>&1 | tail -1
# wait for the old system to leave the bus
i=0; while [ "$(usbids)" = "18d1:d001" ] && [ $i -lt 30 ]; do sleep 1; i=$((i+1)); done
up=0; i=0
while [ $i -lt 45 ]; do
	ids=$(usbids); case "$ids" in *18d1*|*0525*) up=1; break;; esac
	sleep 2; i=$((i+1))
done
if [ $up = 1 ]; then echo "UP: the test kernel shows a USB gadget ($ids)"; exit 0; fi
echo "no gadget in 90 s: restoring 3.18"
F="$PWD/$M/boot-partition-3.18.img"
CATCH_WAIT=300 sh tools/mtk-run.sh "w boot $F;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209" mtk-restore-boot 2>&1 | grep -E "^Wrote|rc=" 
i=0; while ! ping -c 1 -t 2 "$A" >/dev/null 2>&1 && [ $i -lt 60 ]; do sleep 3; i=$((i+1)); done
sleep 8
log="$M/${img%.img}.console.txt"
ssh -o BatchMode=yes -o ConnectTimeout=10 $H "sudo -S -p '' cat /sys/fs/pstore/console-ramoops" < tools/pmb/device-password.txt > "$log" 2>/dev/null
echo "console log: $log, $(wc -c < "$log") bytes, mainline lines: $(grep -a -c 'Linux version 7' "$log")"
