#!/bin/bash
# shot.sh NAME [scale%]: screenshot of the Mac screen (the emulator window)
export DISPLAY=${LABDPY:-:78}; L=${LAB:-/tmp/lab}
w=$(xdotool search --name "ShapeShiftShaver [0-9r]" | head -1)
eval $(xdotool getwindowgeometry --shell $w)
import -window root -crop ${WIDTH}x${HEIGHT}+${X}+${Y} +repage $L/shots/$1.png 2>/dev/null
[ -n "$2" ] && convert $L/shots/$1.png -resize $2% $L/shots/$1.png
echo $L/shots/$1.png
