#!/bin/bash
# click.sh X Y [double|right]: click at Mac screen coordinates (window offset added)
export DISPLAY=${LABDPY:-:78}
w=$(xdotool search --name "ShapeShiftShaver [0-9r]" | head -1)
eval $(xdotool getwindowgeometry --shell $w)
xdotool mousemove $((X + $1)) $((Y + $2)); sleep 0.3
case "$3" in
  double) xdotool click --repeat 2 --delay 120 1;;
  *) xdotool click 1;;
esac
