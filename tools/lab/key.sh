#!/bin/bash
# key.sh KEYS...: xdotool keys to the ShapeShiftShaver window (e.g. Return, super+o, "type:text")
export DISPLAY=${LABDPY:-:78}
w=$(xdotool search --name "ShapeShiftShaver [0-9r]" | head -1)
xdotool windowfocus --sync $w 2>/dev/null
for k in "$@"; do
  case $k in type:*) xdotool type --delay 80 "${k#type:}";; *) xdotool key --delay 60 $k;; esac
  sleep 0.3
done
