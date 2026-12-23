#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Joe <joe@n9tax.com>
#
# simtest.sh - boot RT-11 in SIMH, run the game, type at it, and show the
# screen it left behind.  No terminal needed, so it works from a script.
#
#   tools/simtest.sh [-s SECONDS] [-d KEYGAP] [-f] [KEYS]
#
# KEYS is typed once the title screen is up, one character every KEYGAP
# instructions (default 300000, a simulated second at the throttled speed).
# It is a SIMH SEND string, so "\r" is Return and "\003" is ^C.  Use the
# wasd keys rather than arrows: the gap would split an arrow's escape
# sequence.  -s is how long to let the simulation run in total (default 30);
# -f prints every screen the game cleared, not just the last.
#
#   tools/simtest.sh "x"                 # title screen -> menu
#   tools/simtest.sh -s 60 "x\r\r\r\r"  # into a game
#
# The disk used is a scratch copy of the simulator's system disk with
# build/TTFT.SAV on it, so this never disturbs the real one.
set -euo pipefail

HERE=$(cd "$(dirname "$0")/.." && pwd)
SIMDIR=${SIMDIR:-$HERE/../simh}
SECS=30
GAP=300000
FRAMES=
while getopts "s:d:f" o; do
    case $o in
        s) SECS=$OPTARG ;;
        d) GAP=$OPTARG ;;
        f) FRAMES=--frames ;;
        *) exit 2 ;;
    esac
done
shift $((OPTIND - 1))

WORK=$(mktemp -d "${TMPDIR:-/tmp}/simtest.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

cp "$SIMDIR/disks/rt11sys.dsk" "$WORK/sys.dsk"
python3 "$HERE/tools/rt11fs.py" "$WORK/sys.dsk" put "$HERE/build/TTFT.SAV" TTFT.SAV

{
    echo "set cpu 11/23"
    echo "set cpu 256K"
    echo "set throttle 300K"
    echo "set rl enable"
    echo "set rl0 rl02"
    echo "attach rl0 $WORK/sys.dsk"
    echo "set console speed=9600"
    # The SJ startup file is silent, so the first prompt is the one to answer.
    echo 'expect "\n." send "RUN TTFT\r"; continue'
    # Wait for the game's own prompt rather than guessing how long boot and
    # load take; keys sent early land at the monitor's "." instead.
    if [ -n "${1:-}" ]; then
        echo "expect \"other key to play\" send after=$GAP,delay=$GAP,\"$1\"; continue"
    fi
    echo "boot rl0"
} > "$WORK/run.ini"

# SIMH ignores SIGTERM; only KILL stops it.
timeout -s KILL "$SECS" "$SIMDIR/pdp11" "$WORK/run.ini" < /dev/null \
    > "$WORK/console.log" 2>&1 || true

cp "$WORK/console.log" "$HERE/build/console.log"
python3 "$HERE/tools/vt-replay.py" "$WORK/console.log" --after "RUN TTFT" $FRAMES
