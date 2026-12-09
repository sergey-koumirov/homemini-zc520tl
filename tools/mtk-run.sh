#!/bin/sh
# Catches the phone's preloader at its next start and runs mtkclient commands in one session.
# Usage: mtk-run.sh "cmd1;cmd2;..." [log-name]
# Examples:
#   mtk-run.sh "r expdb /abs/path/expdb.bin"
#   mtk-run.sh "w boot /abs/path/boot.img;da poke 0x10212000 0x22000014;da poke 0x10212014 0x1209"
# The two pokes at the end ask the SoC watchdog for a reset, so the phone restarts by itself.
here="$(cd "$(dirname "$0")" && pwd)"
log="$here/../backup"
py="$here/venv/bin/python"
name="${2:-mtk-run}"
export PYTHONUNBUFFERED=1
export MTK_BROM_SYNCED=1
export MTK_SERIAL_TIMEOUT=3

"$py" "$here/preloader-catch.py" "${CATCH_WAIT:-900}" > "$log/preloader-catch.log" 2>&1
rc=$?
tail -2 "$log/preloader-catch.log"
[ $rc -eq 0 ] || exit 2
# tell whoever is holding the power button to let go: the session must not be cut by a held button
[ "$CATCH_SAY" = "1" ] && ( say "Release" >/dev/null 2>&1 & )

cd "$here/mtkclient" || exit 1
perl -e 'alarm 900; exec @ARGV' "$py" mtk.py --serialport DETECT multi "$1" > "$log/$name.log" 2>&1
echo "mtk rc=$?"
sed 's/\x1b\[[0-9;]*m//g' "$log/$name.log" | tr '\r' '\n' | grep -a -i -E "^Wrote|^Dumped|Successfully wrote|DaHandler - (Dumped|Wrote)|error|fail|traceback" | grep -v "fuse library" | tail -8 | cut -c1-200
