#!/bin/sh
# Settings store test (0.1.47): BasiliskII/src/prefs.cpp on its own.
# Usage: tools/prefs_test/run.sh   (no sudo; needs g++)
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
out=${TMPDIR:-/tmp}/prefs_test.$$
g++ -O1 -g -Wall -DSHEEPSHAVER -I"$here" -I"$top/BasiliskII/src/include" \
	-o "$out" "$here/prefs_test.cpp" "$top/BasiliskII/src/prefs.cpp"
"$out"
rc=$?
rm -f "$out"
exit $rc
