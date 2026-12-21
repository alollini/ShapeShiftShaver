#!/bin/bash
# drwork.sh NAME [ENV=value...]: 68k work for the DR on a fresh disk copy
# (lab): XPress 3.32, a new document, a text box, 12 lines typed, a menu
# pulled; 300 s, then the DR's lines of the profile and the disk check.
# LABHOME: a settings folder with jit68k true (default /tmp/lab/home73).
N=$1; shift
pkill -x ShapeShiftShave; sleep 1
cd "$(dirname "$0")/../.." || exit 1
LABHOME=${LABHOME:-/tmp/lab/home73} SSS_BIN=${SSS_BIN:-/tmp/r72/SheepShaver/src/Unix/ShapeShiftShaver} \
  tools/lab/start.sh "$N" 300 "$@" > /dev/null
sleep 50; tools/lab/key.sh Return; sleep 5			# the alias alert
tools/lab/click.sh 145 100 double; sleep 5			# the programs folder
tools/lab/click.sh 242 218 double; sleep 6			# XPress's folder
tools/lab/click.sh 467 228 double; sleep 35			# the program
tools/lab/key.sh super+n; sleep 3; tools/lab/key.sh Return; sleep 5
tools/lab/click.sh 14 123; sleep 1; tools/lab/drag.sh 100 120 700 500; sleep 2	# text box
tools/lab/click.sh 14 68; sleep 1; tools/lab/click.sh 300 200; sleep 1			# content tool
for i in 1 2 3 4 5 6 7 8 9 10 11 12; do
  tools/lab/key.sh "type:Lorem ipsum dolor sit amet consectetur adipiscing elit sed do eiusmod tempor. " Return
  tools/lab/click.sh 300 $((200 + i * 12))
done
tools/lab/click.sh 190 6; sleep 2; tools/lab/key.sh Escape; sleep 1
tools/lab/shot.sh "$N" 60 > /dev/null
until ! pgrep -x ShapeShiftShave > /dev/null; do sleep 5; done
P=$(ls -t /tmp/lab/share/debug/SSSr* | head -1); echo "$P"
grep -n "were dropped\|in use now\|map of translated\|memory faults\|interpretive emulator\|per second:.*blocks" "$P" | cut -c1-170
(fsck.hfsplus -fn /tmp/lab/run/work.dsk 2>&1 || fsck.hfs -fn /tmp/lab/run/work.dsk 2>&1) | tail -1
