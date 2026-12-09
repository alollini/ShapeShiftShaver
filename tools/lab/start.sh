#!/bin/bash
# start.sh NAME SECONDS [ENV=value...]: a lab session in the background on a
# FRESH disk copy (Xvfb :78), profile written and quit at SECONDS. Drive it
# with click.sh / key.sh, see it with shot.sh; fsck the copy after it ends.
name=$1 secs=$2; shift 2
L=${LAB:-/tmp/lab}
pgrep -f "Xvfb :78" > /dev/null || { Xvfb :78 -screen 0 1280x1024x24 > $L/xvfb78.log 2>&1 & sleep 2; }
cp $L/pristine.dsk $L/run/work.dsk; chmod u+w $L/run/work.dsk
env DISPLAY=:78 HOME=${LABHOME:-$L/home} SSS_NO_ALERTS=1 SDL_AUDIODRIVER=dummy SSS_PROFILE_SECONDS=$secs "$@" \
  nohup timeout $((secs + 60)) ${SSS_BIN:-/tmp/sss_nz/SheepShaver/src/Unix/ShapeShiftShaver} > $L/$name.log 2>&1 &
echo "started $name pid $!"
