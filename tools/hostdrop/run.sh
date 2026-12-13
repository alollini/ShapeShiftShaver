#!/bin/sh
# run.sh: build and run the test of files dropped on the window
# (BasiliskII/src/host_drop.cpp) in a scratch folder. Linux and macOS
# (macOS: with its own resource forks and Finder info). Exit status 0 when
# every check passes.
set -e
here=$(cd "$(dirname "$0")" && pwd); top=$here/../..
out=$(mktemp -d)
stub=$top/tools/extfs_ad/stub		# host types only (sysdeps.h, cpu_emulation.h)
if [ "$(uname)" = Darwin ]; then
  cxx="clang++ -std=c++11"
else
  cxx="g++ -std=c++11 -pthread"
fi
$cxx -O1 -Wall -Wno-unused-function -DHOSTDROP_TEST -I"$stub" -I"$top/BasiliskII/src/include" \
  "$here/test.cpp" "$top/BasiliskII/src/host_drop.cpp" -o "$out/hostdrop_test"
"$out/hostdrop_test" "$out"
rm -rf "$out"
