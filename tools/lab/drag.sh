#!/bin/bash
# drag.sh X1 Y1 X2 Y2: drag in Mac screen coordinates (lab)
export DISPLAY=${LABDPY:-:78}
w=$(xdotool search --name "ShapeShiftShaver [0-9r]" | head -1)
eval $(xdotool getwindowgeometry --shell $w)
xdotool mousemove $((X + $1)) $((Y + $2)); sleep 0.4
xdotool mousedown 1; sleep 0.4
n=12
for i in $(seq 1 $n); do
  xdotool mousemove $((X + $1 + ($3 - $1) * i / n)) $((Y + $2 + ($4 - $2) * i / n)); sleep 0.08
done
sleep 0.8; xdotool mouseup 1
