#!/bin/sh
# Reads the stock partitions with mtkclient (nothing is written to the phone); docs/GUIDE.md, 6.4.
#
# Route: preloader mode. At every start the phone's preloader listens on USB for a moment;
# preloader-catch.py answers it, the preloader then stays in download mode with the RAM already
# set up, and mtkclient reads the partitions through it.
# (Boot-ROM mode, entered with both volume keys, is a dead end here: there the RAM is not set up,
# the preloader is not in memory, and memory settings borrowed from a sibling device hang the phone.)
here="$(cd "$(dirname "$0")" && pwd)"
out="$here/../backup/stock"
log="$here/../backup"
mkdir -p "$out"
py="$here/venv/bin/python"
export PYTHONUNBUFFERED=1
# mtkclient patches for this Mac: accept a port that already did the start sequence
export MTK_BROM_SYNCED=1
# ...and wait up to 3 s for answers on the serial port instead of 20 ms
export MTK_SERIAL_TIMEOUT=3

echo "== waiting for the phone to start (preloader)"
"$py" "$here/preloader-catch.py" 1500 > "$log/preloader-catch.log" 2>&1
rc=$?
cat "$log/preloader-catch.log"
[ $rc -eq 0 ] || exit 2

cd "$here/mtkclient" || exit 1
echo "== reading partitions (userdata and cache skipped)"
perl -e 'alarm 3000; exec @ARGV' "$py" mtk.py rl "$out" --skip userdata,cache --serialport > "$log/mtk-rl.log" 2>&1
echo "rl rc=$?"
