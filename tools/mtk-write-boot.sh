#!/bin/sh
# Writes one boot image to the phone's boot partition (for debugging a first start).
# THIS WRITES TO THE PHONE: the boot partition only. The stock one is backup/stock/boot.bin.
# Usage: mtk-write-boot.sh path/to/boot.img
# Start it, then let the phone restart with the cable in and no button held.
here="$(cd "$(dirname "$0")" && pwd)"
log="$here/../backup"
py="$here/venv/bin/python"
img="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
[ -s "$img" ] || { echo "missing image: $1"; exit 1; }
export PYTHONUNBUFFERED=1
export MTK_BROM_SYNCED=1
export MTK_SERIAL_TIMEOUT=3

echo "== waiting for the phone to start (preloader); will write $(basename "$img")"
"$py" "$here/preloader-catch.py" 1500 > "$log/preloader-catch.log" 2>&1
rc=$?
cat "$log/preloader-catch.log"
[ $rc -eq 0 ] || exit 2

cd "$here/mtkclient" || exit 1
perl -e 'alarm 600; exec @ARGV' "$py" mtk.py w boot "$img" --serialport > "$log/mtk-write-boot.log" 2>&1
echo "write rc=$?"
sed 's/\x1b\[[0-9;]*m//g' "$log/mtk-write-boot.log" | tr '\r' '\n' | grep -a -i -E "^Wrote|error|fail|traceback" | tail -5
