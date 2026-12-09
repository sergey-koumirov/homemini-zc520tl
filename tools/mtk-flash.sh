#!/bin/sh
# Writes Linux to the phone (docs/GUIDE.md, 6.10).
# THIS WRITES TO THE PHONE: boot (kernel + initramfs) and userdata (root filesystem).
# The stock boot is in backup/stock/boot.bin and can be written back the same way.
#
# The bootloader is left locked: the lock-state partition (seccfg) of this phone is blank, and
# mtkclient would have to invent a record for it. The bootloader (lk) only shows a "Red State"
# warning for an unsigned kernel and, by its own text, boots after 5 seconds.
#
# Start it, then: phone switched off, plug the cable in, press nothing.
here="$(cd "$(dirname "$0")" && pwd)"
img="$here/../backup/ours"
log="$here/../backup"
py="$here/venv/bin/python"
export PYTHONUNBUFFERED=1
export MTK_BROM_SYNCED=1
export MTK_SERIAL_TIMEOUT=3

for f in boot.img asus-zenfone3max.img; do
	[ -s "$img/$f" ] || { echo "missing $img/$f"; exit 1; }
done

echo "== waiting for the phone to start (preloader)"
"$py" "$here/preloader-catch.py" 1500 > "$log/preloader-catch.log" 2>&1
rc=$?
cat "$log/preloader-catch.log"
[ $rc -eq 0 ] || exit 2

cd "$here/mtkclient" || exit 1
echo "== writing boot and userdata, resetting"
perl -e 'alarm 3000; exec @ARGV' "$py" mtk.py --serialport DETECT multi \
	"w boot,userdata $img/boot.img,$img/asus-zenfone3max.img;reset" \
	> "$log/mtk-flash.log" 2>&1
echo "flash rc=$?"
