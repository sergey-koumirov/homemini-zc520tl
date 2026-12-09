#!/bin/sh
# Reads the kernel's crash-surviving log out of the phone's RAM after a failed start.
# The kernel keeps its last messages at fixed addresses (from the stock device tree):
#   ram_console 0x43f00000, 64 KB;  pstore 0x43f10000, 896 KB.
# They survive a restart as long as the phone did not lose power for long.
# Nothing is written to the phone.
#
# Start it, then restart the phone with the cable in (hold Power until the logo reappears, release at once).
here="$(cd "$(dirname "$0")" && pwd)"
log="$here/../backup"
py="$here/venv/bin/python"
out="$log/lastlog-$(date +%H%M%S).bin"
export PYTHONUNBUFFERED=1
export MTK_BROM_SYNCED=1
export MTK_SERIAL_TIMEOUT=3

echo "== waiting for the phone to start (preloader)"
"$py" "$here/preloader-catch.py" 1500 > "$log/preloader-catch.log" 2>&1
rc=$?
cat "$log/preloader-catch.log"
[ $rc -eq 0 ] || exit 2

cd "$here/mtkclient" || exit 1
perl -e 'alarm 600; exec @ARGV' "$py" mtk.py da peek 0x43f00000 0x100000 --filename "$out" --serialport > "$log/mtk-lastlog.log" 2>&1
echo "peek rc=$?  file: $out"
ls -la "$out" 2>/dev/null
