#!/bin/bash
# boot.sh NAME SECONDS SHOT_EVERY [keep|fresh] [ENV=value...]: boot a FRESH copy
# of the pristine disk under Xvfb :78 with the lab engine (no address 0),
# screenshots every SHOT_EVERY s, profile written and quit at SECONDS; then
# fsck -n on the copy. See README.txt.
name=$1 secs=$2 every=$3 keep=$4; shift 4
L=${LAB:-/tmp/lab}
pgrep -f "Xvfb :78" > /dev/null || { Xvfb :78 -screen 0 1280x1024x24 > $L/xvfb78.log 2>&1 & sleep 2; }
if [ "$keep" != keep ]; then cp $L/pristine.dsk $L/run/work.dsk; chmod u+w $L/run/work.dsk; fi
env DISPLAY=:78 HOME=${LABHOME:-$L/home} SSS_NO_ALERTS=1 SDL_AUDIODRIVER=dummy SSS_PROFILE_SECONDS=$secs "$@" \
  timeout $((secs + 60)) ${SSS_BIN:-/tmp/sss_nz/SheepShaver/src/Unix/ShapeShiftShaver} > $L/$name.log 2>&1 &
pid=$!
t=0
while kill -0 $pid 2>/dev/null; do
  sleep $every; t=$((t + every))
  DISPLAY=:78 import -window root $L/shots/$name-$(printf %03d $t).png 2>/dev/null
done
wait $pid; echo "$name exit $?"
timeout 120 fsck.hfsplus -n -f $L/run/work.dsk 2>&1 | tail -1
