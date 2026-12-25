#!/bin/bash
# Test of the CD player (BasiliskII/src/bincue.cpp), no drive, disc nor sound
# card needed. Three builds: plain, address and undefined-behaviour checks,
# thread checks. Needs SDL 2's headers and library. Status 0: all passed.
set -e
here=$(cd "$(dirname "$0")" && pwd); top=$(cd "$here/../.." && pwd)
stub=$top/tools/extfs_ad/stub		# host types only (sysdeps.h)
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
: > "$out/config.h"					# (my_sdl.h asks for it)
# SDL says hello to the desktop's D-Bus, whose library keeps a buffer: not ours
echo "leak:libdbus" > "$out/lsan"; export LSAN_OPTIONS=suppressions=$out/lsan:print_suppressions=0
rc=0
for s in "" "-fsanitize=address,undefined" "-fsanitize=thread"; do
  echo "${s:-plain}"
  g++ -std=gnu++14 -O1 -g $s -DBINCUE -DUSE_SDL_AUDIO=1 \
    -include assert.h -I"$out" -I"$stub" -I"$top/BasiliskII/src/include" -I"$top/BasiliskII/src/SDL" $(sdl2-config --cflags) \
    "$here/test.cpp" "$top/BasiliskII/src/bincue.cpp" $(sdl2-config --libs) -o "$out/t"
  "$out/t" "$out" || rc=1
done
exit $rc
