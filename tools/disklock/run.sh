#!/bin/sh
# One emulator at a time on a disk image (BasiliskII/src/include/disk_lock.h):
# the test, built as C and as C++. No sudo; its files go when it ends.
set -e
here=$(cd "$(dirname "$0")" && pwd)
inc=$here/../../BasiliskII/src/include
for as in "${CC:-cc} -std=gnu99 -x c" "${CXX:-c++} -std=c++11 -x c++"; do
	d=$(mktemp -d "${TMPDIR:-/tmp}/disklock.XXXXXX")
	trap 'rm -rf "$d"' EXIT
	$as -Wall -Wextra -O1 -I "$inc" -o "$d/test" "$here/test.c"
	mkdir "$d/disks"
	"$d/test" "$d/disks"
	rm -rf "$d"
done
