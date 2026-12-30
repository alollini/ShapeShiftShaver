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
${CXX:-g++} -std=c++11 -Wall -Wextra -Werror -I"$H" -DHOST_INPUT_DEVICES="\"$T/devices\"" -DHOST_HID_APPLE="\"$T/\"" "$T/t.cpp" -o "$T/t"
n=0; bad=0
look() { # what, vendor, handlers, swap_opt_cmd, swap_ctrl_cmd, right answer
	printf 'I: Bus=0019 Vendor=0000 Product=0001 Version=0000\nN: Name="Power Button"\nH: Handlers=kbd event0 \nB: KEY=10000000000000 0\n\nI: Bus=0003 Vendor=%s Product=0250 Version=0111\nN: Name="Apple Keyboard"\nH: Handlers=%s \nB: KEY=1f0000 0\n\nI: Bus=0003 Vendor=046d Product=c077 Version=0111\nN: Name="Mouse"\nH: Handlers=mouse0 event5 \n' "$2" "$3" > "$T/devices"
	rm -f "$T"/swap_*; [ "$4" = - ] || { echo "$4" > "$T/swap_opt_cmd"; echo "$5" > "$T/swap_ctrl_cmd"; }
	got=$("$T/t"); n=$((n + 1))
	if [ "$got" = "$6 " ]; then echo "ok     $1"; else echo "WRONG  $1: $got, not $6"; bad=$((bad + 1)); fi
}
asis="36 36 3a 3a 37 37"; none="ffffffff ffffffff ffffffff ffffffff ffffffff ffffffff"
look "Apple, by cable"                       05ac "sysrq kbd leds event4" 0 0 "$asis"
look "Apple, Bluetooth"                      004c "sysrq kbd event4"      0 0 "$asis"
look "Apple, without Linux's own driver"     05ac "sysrq kbd event4"      - - "$asis"
look "Option and Command exchanged by Linux" 05ac "sysrq kbd event4"      1 0 "36 36 37 37 3a 3a"
look "the same, the left keys only"          05ac "sysrq kbd event4"      2 0 "36 36 37 3a 3a 37"
look "Control and Command exchanged"         05ac "sysrq kbd event4"      0 1 "37 37 3a 3a 36 36"
look "the same, written Y and N"             05ac "sysrq kbd event4"      N Y "37 37 3a 3a 36 36"
look "another maker's keyboard"              046d "sysrq kbd event4"      0 0 "$none"
look "Apple's remote control receiver"       05ac "kbd event4"            0 0 "$none"
rm -f "$T/devices"; got=$("$T/t"); n=$((n + 1)); [ "$got" = "$none " ] && echo "ok     no list of devices" || { echo "WRONG  no list: $got"; bad=$((bad + 1)); }
echo "$n checks, $bad wrong"; [ $bad = 0 ]
