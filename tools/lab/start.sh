#!/bin/bash
# start.sh NAME SECONDS [ENV=value...]: a lab session in the background on a
# FRESH disk copy (Xvfb :78), profile written and quit at SECONDS. Drive it
# with click.sh / key.sh, see it with shot.sh; fsck the copy after it ends.
name=$1 secs=$2; shift 2
L=${LAB:-/tmp/lab}
D=${LABDPY:-:78}							# another display: LABDPY=:82, its size LABSIZE=3840x2160
pgrep -f "Xvfb $D" > /dev/null || { Xvfb $D -screen 0 ${LABSIZE:-1280x1024}x24 > $L/xvfb${D#:}.log 2>&1 & sleep 2; }
cp $L/pristine.dsk $L/run/work.dsk; chmod u+w $L/run/work.dsk
env DISPLAY=$D HOME=${LABHOME:-$L/home} SSS_NO_ALERTS=1 SDL_AUDIODRIVER=dummy SSS_PROFILE_SECONDS=$secs "$@" \
  nohup timeout $((secs + 60)) ${SSS_BIN:-/tmp/sss_nz/SheepShaver/src/Unix/ShapeShiftShaver} > $L/$name.log 2>&1 &
echo "started $name pid $!"
