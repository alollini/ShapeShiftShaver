#!/bin/sh
# Build disktest from disk.cpp and check it against the expected answers.
set -e
HERE=$(cd "$(dirname "$0")" && pwd); T=${TMPDIR:-/tmp}/disktest; mkdir -p "$T"
sed -n '/BEGIN partition and volume checks/,/END partition and volume checks/p' \
	"$HERE/../../SheepShaver/src/disk.cpp" > "$T/checks.inc"
${CXX:-c++} -O1 -Wall -Wno-unused-function -I"$T" -o "$T/disktest" "$HERE/disktest.cpp"
python3 "$HERE/mkimages.py" "$T/img"
"$T/disktest" "$T"/img/*.img > "$T/result.txt"
if diff -u "$HERE/expected.txt" "$T/result.txt"; then echo "disktest: all OK"; else echo "disktest: DIFFERENT"; exit 1; fi
