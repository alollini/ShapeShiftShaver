#!/bin/sh
# applekeys.sh (r91; Linux): an Apple keyboard's Ctrl, Alt and Super keys give Mac
# OS what is printed on them (host_keyboard.h, apple_modifier), whatever Linux's
# own driver exchanges; another keyboard, a mouse or a remote control: -1, the
# keyboard map decides. Lists of devices as Linux writes them, invented here.
set -e
H=$(cd "$(dirname "$0")/../../BasiliskII/src/include" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.cpp" <<'C'
#include "host_keyboard.h"
int main(void) { for (int i = 0; i < 6; i++) printf("%x ", apple_modifier(i)); return 0; }
C
${CXX:-g++} -std=c++11 -Wall -Wextra -Werror -I"$H" -DHOST_INPUT_DEVICES="\"$T/devices\"" -DHOST_HID_APPLE="\"$T/\"" -DHOST_MADE_BY="\"$T/made_by\"" "$T/t.cpp" -o "$T/t"
n=0; bad=0
K64="10000 0 0 0 1007b00001007 ff9f207ac14057ff ffbeffdfffefffff fffffffffffffffe"	# an Apple keyboard's keys, 64 and 32 bits
K32="10000 0 0 0 0 0 0 0 1007b 1007 ff9f207a c14057ff ffbeffdf ffefffff ffffffff fffffffe"
look() { # what, vendor, handlers, keys, swap_opt_cmd, swap_ctrl_cmd, the computer's maker, right answer
	printf 'I: Bus=0019 Vendor=0000 Product=0001 Version=0000\nN: Name="Power Button"\nH: Handlers=kbd event0 \nB: KEY=10000000000000 0\n\nI: Bus=0003 Vendor=%s Product=0250 Version=0111\nN: Name="Apple Inc. Apple Keyboard"\nP: Phys=usb-0000:00:1d.0-1.3/input0\nH: Handlers=%s \nB: PROP=0\nB: EV=120013\nB: KEY=%s\nB: MSC=10\nB: LED=1f\n\nI: Bus=0003 Vendor=046d Product=c077 Version=0111\nN: Name="Mouse"\nH: Handlers=mouse0 event5 \nB: KEY=ff0000 0 0 0 0\n\n' "$2" "$3" "$4" > "$T/devices"
	rm -f "$T"/swap_* "$T/made_by"; [ "$5" = - ] || { echo "$5" > "$T/swap_opt_cmd"; echo "$6" > "$T/swap_ctrl_cmd"; }
	[ "$7" = - ] || echo "$7" > "$T/made_by"
	got=$("$T/t"); n=$((n + 1))
	if [ "$got" = "$8 " ]; then echo "ok     $1"; else echo "WRONG  $1: $got, not $8"; bad=$((bad + 1)); fi
}
asis="36 36 3a 3a 37 37"; none="ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff"; S="sysrq kbd leds event4"
look "Apple, by cable"                        05ac "$S"              "$K64" 0 0 "Dell Inc."  "$asis"
look "Apple, Bluetooth"                       004c "sysrq kbd event4" "$K64" 0 0 -           "$asis"
look "Apple, no sysrq handler (r91 failed)"   05ac "kbd leds event4" "$K64" 0 0 -            "$asis"
look "Apple, a list in words of 32 bits"      05ac "kbd leds event4" "$K32" 0 0 -            "$asis"
look "Apple, without Linux's own driver"      05ac "$S"              "$K64" - - -            "$asis"
look "Option and Command exchanged by Linux"  05ac "$S"              "$K64" 1 0 "Apple Inc." "36 36 37 37 3a 3a"
look "the same, the left keys only"           05ac "$S"              "$K64" 2 0 "Apple Inc." "36 36 37 3a 3a 37"
look "Control and Command exchanged"          05ac "$S"              "$K64" 0 1 "Apple Inc." "37 37 3a 3a 36 36"
look "the same, written Y and N"              05ac "$S"              "$K64" N Y "Apple Inc." "37 37 3a 3a 36 36"
look "another maker's keyboard on a PC"       046d "$S"              "$K64" 0 0 "Dell Inc."  "$none"
look "another maker's keyboard on a Mac"      046d "$S"              "$K64" 1 0 "Apple Inc." "$asis"
look "Apple's remote control on a PC"         05ac "kbd event4"      "4400000000 0 0 c00000000000 0" 0 0 "Dell Inc." "$none"
rm -f "$T/devices" "$T/made_by"; got=$("$T/t"); n=$((n + 1)); [ "$got" = "$none " ] && echo "ok     no list of devices" || { echo "WRONG  no list: $got"; bad=$((bad + 1)); }
echo "Apple Inc." > "$T/made_by"; got=$("$T/t"); n=$((n + 1)); [ "$got" = "$asis " ] && echo "ok     no list, a Mac" || { echo "WRONG  no list, a Mac: $got"; bad=$((bad + 1)); }
echo "$n checks, $bad wrong"; [ $bad = 0 ]
