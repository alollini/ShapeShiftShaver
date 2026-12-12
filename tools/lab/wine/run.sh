#!/bin/sh
# run.sh NAME SECONDS [ENV=value...]: the Windows build under Wine on a FRESH
# copy of the lab disk (LAB/pristine.dsk), profile written and quit at SECONDS.
# Its settings: WIN/run/ShapeShiftShaver_prefs (CRLF text; ROM "Mac OS ROM"
# and disk "MacOS9.dsk" next to the program, shared folder UNIX).
WIN=${WIN:-/tmp/win}; L=${LAB:-/tmp/lab}; name=$1 secs=$2; shift 2
cd $WIN/run || exit 1
pgrep -f "Xvfb :78" > /dev/null || { Xvfb :78 -screen 0 1280x1024x24 > $WIN/xvfb78.log 2>&1 & sleep 2; }
cp $L/pristine.dsk MacOS9.dsk; chmod u+w MacOS9.dsk
[ -f ShapeShiftShaver_prefs ] || printf '%s\r\n' "rom Mac OS ROM" "disk MacOS9.dsk" "extfs UNIX" "nogui true" > ShapeShiftShaver_prefs
env WINEPREFIX=$WIN/prefix WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" XDG_RUNTIME_DIR=/run/user/$(id -u) \
  DISPLAY=:78 SSS_NO_ALERTS=1 SDL_AUDIODRIVER=dummy SSS_PROFILE_SECONDS=$secs "$@" \
  nohup timeout $((secs + 90)) /usr/lib/wine/wine64 ShapeShiftShaver.exe > $WIN/$name.log 2>&1 &
echo "started $name pid $! (stop: WINEPREFIX=$WIN/prefix /usr/lib/wine/wineserver64 -k)"
