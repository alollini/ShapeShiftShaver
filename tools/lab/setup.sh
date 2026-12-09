#!/bin/sh
# setup.sh ROM DISK.zip|DISK.dsk: lab folder ($LAB, default /tmp/lab) with a
# read-only pristine copy of the disk and a settings file. See README.txt.
set -e
LAB=${LAB:-/tmp/lab}; rom=$1; disk=$2
[ -f "$rom" ] && [ -f "$disk" ] || { echo "usage: setup.sh ROM DISK.zip|DISK.dsk"; exit 1; }
mkdir -p "$LAB/run" "$LAB/share" "$LAB/shots" "$LAB/home/.config/ShapeShiftShaver" "$LAB/unzipped"
case "$disk" in
  *.zip) unzip -q -o "$disk" -d "$LAB/unzipped"		# a folder of its own (untrusted data)
         disk=$(find "$LAB/unzipped" -path '*__MACOSX*' -prune -o \( -name '*.dsk' -o -name '*.img' \
           -o -name '*.hfv' \) ! -name '._*' -print | head -1);;	# not the Finder's ._ copies
esac
cp "$disk" "$LAB/pristine.dsk"; chmod a-w "$LAB/pristine.dsk"
cat > "$LAB/home/.config/ShapeShiftShaver/prefs" <<PREFS
rom $(cd "$(dirname "$rom")" && pwd)/$(basename "$rom")
disk $LAB/run/work.dsk
extfs $LAB/share
screen win/1024/768
ramsize 268435456
nogui true
nocdrom true
nosound true
ether slirp
keycodes false
ignoresegv true
ignoreillegal true
jit true
jit68k false
idlewait true
profilenext false
profile true
PREFS
echo "lab ready in $LAB (pristine.dsk read-only); engine: see README.txt step 2"
