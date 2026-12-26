#!/bin/bash
#
# Runs BMMainframe in the host simulator in real time, shown in a web page:
#
#   tools/hostsim/live.sh [SYSTEM_DIRECTORY] [PORT]
#
# then open http://127.0.0.1:PORT/ (default port 8064). The simulator's SD
# card is tools/hostsim/out/live, set up as the Pi's: the system (a folder with
# its .cnf and disks) is linked into its mainframe folder, and its disks ARE
# WRITTEN TO. Without one, a small test disk is IPLed. Choosing Reboot (or Shut
# Down) in the menu starts it again. Ctrl+C stops it.
#
set -u

HERE=$(cd "$(dirname "$0")" && pwd)
SYSTEM=${1:-}
PORT=${2:-8064}
CARD=$HERE/out/live

make -s -C "$HERE" -j4 || exit 1

mkdir -p "$CARD"/{mainframe,jobs}
if [ -n "$SYSTEM" ]; then
    SYSTEM=$(cd "$SYSTEM" && pwd) || exit 1
    ln -sfn "$SYSTEM" "$CARD/mainframe/$(basename "$SYSTEM")"
elif [ -z "$(ls "$CARD/mainframe")" ]; then
    python3 "$HERE/make_test_disk.py" "$CARD/mainframe/test"
fi
cd "$CARD" || exit 1
while true; do
    BMMAINFRAME_LIVE=$PORT BMMAINFRAME_CMDLINE="root=$CARD ${BMMAINFRAME_CMDLINE:-}" \
        "$HERE/build/bmmainframe_sim" < /dev/null
    status=$?
    [ $status -ne 0 ] && exit $status
    echo "[live] restarting"
    sleep 1
done
