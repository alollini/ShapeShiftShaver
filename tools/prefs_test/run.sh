#!/bin/sh
# Settings store test (0.1.47): BasiliskII/src/prefs.cpp on its own, then
# (r77) the settings file's saving, prefs_unix.cpp, then (r82) the defaults
# that changed, prefs_items.cpp.
# Usage: tools/prefs_test/run.sh   (no sudo; needs g++)
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/prefs_test.XXXXXX")
trap 'rm -rf "$out"' EXIT
g++ -O1 -g -Wall -DSHEEPSHAVER -I"$here" -I"$top/BasiliskII/src/include" \
	-o "$out/t" "$here/prefs_test.cpp" "$top/BasiliskII/src/prefs.cpp"
"$out/t"
cp "$top/BasiliskII/src/Unix/prefs_unix.cpp" "$out"		# (away from its own sysdeps.h)
g++ -O1 -g -Wall -DSHEEPSHAVER -include unistd.h -include stdlib.h -include string.h -I"$here" -I"$top/BasiliskII/src/include" \
	-o "$out/s" "$here/save_test.cpp" "$top/BasiliskII/src/prefs.cpp" "$out/prefs_unix.cpp"
mkdir "$out/d"
"$out/s" "$out/d"
cp "$top/SheepShaver/src/prefs_items.cpp" "$out"
g++ -O1 -g -Wall -DSHEEPSHAVER -include unistd.h -include stdlib.h -include string.h -I"$here" -I"$top/BasiliskII/src/include" \
	-o "$out/n" "$here/defaults_test.cpp" "$top/BasiliskII/src/prefs.cpp" "$out/prefs_unix.cpp" "$out/prefs_items.cpp"
mkdir "$out/e"
"$out/n" "$out/e"
