#!/bin/sh
# Builds and runs test_serial.cpp with the repository's serial_unix.cpp (or
# another copy of it: sh run.sh TREE FILE) and the configuration of a Linux
# tree already configured (TREE: .../SheepShaver/src/Unix, for config.h)
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
tree=${1:-$repo/SheepShaver/src/Unix}
file=${2:-$repo/BasiliskII/src/Unix/serial_unix.cpp}
[ -f "$tree/config.h" ] || { echo "no config.h in $tree: give a configured tree"; exit 2; }
out=$(mktemp -d)
# copied: beside the original, "sysdeps.h" would be Basilisk II's
cp "$file" "$out/serial_unix.cpp"; cp "$here/test_serial.cpp" "$out/"
cd "$tree" && g++ -g -O1 -w -DHAVE_CONFIG_H -D_REENTRANT -DUSE_JIT -I../kpx_cpu/include -I../kpx_cpu/src \
	-I../include -I. -I../CrossPlatform "$out/test_serial.cpp" "$out/serial_unix.cpp" \
	-x c "$repo/BasiliskII/src/Unix/sshpty.c" "$repo/BasiliskII/src/Unix/strlcpy.c" \
	-o "$out/t" -Wl,--wrap=tcsetattr -lutil -lpthread && "$out/t"
r=$?
rm -rf "$out"
exit $r
