#!/bin/bash
# loop.sh BINARY N SECONDS TAG: N starts of Mac OS of SECONDS each, on fresh
# copies of the disk; one line a start in $LAB/loop/TAG.txt: desktop reached or
# not, crashed or not, the profile's name (r77). For rare faults: BINARY built
# with a shorter clock tick (docs/manual.txt section 11), DPY=:79 in a second
# terminal for a second loop beside the first. DR=false: without the 68k
# translator. Uses the settings in LABHOME (default: the lab's).
set -u
LAB=${LAB:-/tmp/lab}; bin=$1 n=$2 secs=$3 tag=$4; dpy=${DPY:-:78}; id=${dpy#:}
base=${LABHOME:-$LAB/home}/.config/ShapeShiftShaver
H=$LAB/loop/home$id; C=$H/.config/ShapeShiftShaver; S=$LAB/loop/share$id; mkdir -p "$C" "$S"
pgrep -f "Xvfb $dpy " > /dev/null || { Xvfb $dpy -screen 0 1280x1024x24 > /dev/null 2>&1 & sleep 2; }
cp "$base"/* "$C/"
sed -i "s|^disk .*|disk $LAB/loop/$id.dsk|; s|^extfs .*|extfs $S|; s/^jit68k .*/jit68k ${DR:-true}/" "$C/prefs"
for i in $(seq 1 $n); do
	cp $LAB/pristine.dsk "$LAB/loop/$id.dsk"; chmod u+w "$LAB/loop/$id.dsk"
	log=$LAB/loop/$tag-$i.log
	env DISPLAY=$dpy HOME="$H" SSS_NO_ALERTS=1 SDL_AUDIODRIVER=dummy SSS_PROFILE_SECONDS=$secs \
		timeout -k 5 $((secs + 15)) "$bin" > "$log" 2>&1
	p=$(ls -t "$S"/debug/SSS* 2>/dev/null | head -1)
	echo "$tag $i desktop=$(grep -a -c 'desktop ready) [0-9]' "$p") crash=$(grep -a -c 'crashed' "$log")" \
		"$(grep -a -m1 'crashed' "$log" | cut -c1-110) $(basename "$p")" >> "$LAB/loop/$tag.txt"
done
rm -f "$LAB/loop/$id.dsk"
echo "$tag: $(grep -c "^$tag " "$LAB/loop/$tag.txt") starts, $(grep -c 'crash=[1-9]' "$LAB/loop/$tag.txt") crashed, $(grep -c 'desktop=0' "$LAB/loop/$tag.txt") without a desktop"
