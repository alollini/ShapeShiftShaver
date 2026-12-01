#!/bin/sh
# Tests of the compact-copy tool on real HFS / HFS+ volumes (no root needed).
# Needs: c++, python3, hfsutils (hformat, hcopy), hfsprogs (mkfs.hfsplus,
# fsck.hfsplus), zip. Prints PASS lines; any failure exits non-zero.
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SRC=$HERE/../../SheepShaver/src/include
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export HOME=$T						# hfsutils keeps its state in $HOME
c++ -O2 -Wall -I"$SRC" -o "$T/dskc" "$HERE/main.cpp"
PY="python3 -I $HERE/mkimages.py"
fail() { echo "FAIL: $*"; exit 1; }
zsize() { (cd "$(dirname "$1")" && rm -f z.zip && zip -q -9 z.zip "$(basename "$1")" && stat -c %s z.zip); }

# 1. Plain HFS with files, some deleted (their bytes stay in free blocks)
dd if=/dev/zero of="$T/hfs.dsk" bs=1M count=16 2>/dev/null
hformat -l Test "$T/hfs.dsk" >/dev/null
for i in 1 2 3 4 5 6; do head -c $((300000 * i)) /dev/urandom > "$T/f$i"; hcopy -r "$T/f$i" :; done
hdel f2 f4 f5; humount
"$T/dskc" "$T/hfs.dsk" >/dev/null || fail "HFS: tool refused"
[ -f "$T/hfs-compact.dsk" ] || fail "HFS: default name"
hmount "$T/hfs-compact.dsk" >/dev/null
for i in 1 3 6; do hcopy -r ":f$i" "$T/back$i"; cmp -s "$T/f$i" "$T/back$i" || fail "HFS: file f$i changed"; done
[ "$(hls | tr -s ' \n' ' ')" = "f1 f3 f6 " ] || fail "HFS: listing changed"; humount
a=$(zsize "$T/hfs.dsk"); b=$(zsize "$T/hfs-compact.dsk")
[ "$b" -lt $((a / 2)) ] || fail "HFS: zip not smaller ($a -> $b)"
echo "PASS HFS: files intact, zip $a -> $b bytes"

# 2. HFS+: clean volume with old data in free space -> the copy passes fsck
dd if=/dev/zero of="$T/hc.dsk" bs=1M count=24 2>/dev/null
mkfs.hfsplus -v Test "$T/hc.dsk" >/dev/null
$PY hfsplus "$T/hc.dsk" 0 >/dev/null
"$T/dskc" "$T/hc.dsk" >/dev/null || fail "HFS+ clean: tool refused"
fsck.hfsplus -fn "$T/hc-compact.dsk" >/dev/null 2>&1 || fail "HFS+ clean: copy fails fsck"
echo "PASS HFS+ clean volume: copy passes fsck"

#    and a used area (blocks marked in use, random bytes) that must survive
dd if=/dev/zero of="$T/hp.dsk" bs=1M count=24 2>/dev/null
mkfs.hfsplus -v Test "$T/hp.dsk" >/dev/null
set -- $($PY hfsplus "$T/hp.dsk"); KO=$1; KN=$2
fsck.hfsplus -fn "$T/hp.dsk" 2>&1 | tail -n +2 >"$T/fsck0" || true
"$T/dskc" "$T/hp.dsk" "$T/hp2.dsk" >/dev/null || fail "HFS+: tool refused"
fsck.hfsplus -fn "$T/hp2.dsk" 2>&1 | tail -n +2 >"$T/fsck1" || true	# minus the name line
diff -q "$T/fsck0" "$T/fsck1" >/dev/null || fail "HFS+: fsck differs after compaction"
cmp -s -i "$KO:$KO" -n "$KN" "$T/hp.dsk" "$T/hp2.dsk" || fail "HFS+: used blocks changed"
a=$(zsize "$T/hp.dsk"); b=$(zsize "$T/hp2.dsk")
[ "$b" -lt $((a / 4)) ] || fail "HFS+: zip not smaller ($a -> $b)"
echo "PASS HFS+: used blocks intact, fsck unchanged, zip $a -> $b bytes"

# 3. Mac OS 9 style: HFS+ inside an HFS wrapper, in an Apple partition map
$PY wrap "$T/hp.dsk" "$T/wr.dsk"
set -- $($PY apm "$T/wr.dsk" "$T/apm.dsk"); DO=$1; DN=$2
"$T/dskc" "$T/apm.dsk" "$T/apm2.dsk" > "$T/out" || fail "APM: tool refused"
grep -q "HFS+ (in HFS wrapper)" "$T/out" || fail "APM: wrapper not found"
cmp -s -i "$DO:$DO" -n "$DN" "$T/apm.dsk" "$T/apm2.dsk" || fail "APM: driver partition changed"
a=$(zsize "$T/apm.dsk"); b=$(zsize "$T/apm2.dsk")
[ "$b" -lt $((a / 4)) ] || fail "APM: zip not smaller ($a -> $b)"
echo "PASS partition map + HFS wrapper: driver intact, zip $a -> $b bytes"

# 4. Refusals: volume in use, existing output, not a Mac disk
cp "$T/hp.dsk" "$T/dirty.dsk"; $PY dirty "$T/dirty.dsk"
"$T/dskc" "$T/dirty.dsk" >/dev/null 2>&1 && fail "dirty volume accepted"
[ -f "$T/dirty-compact.dsk" ] && fail "dirty volume: copy left behind"
"$T/dskc" "$T/hp.dsk" "$T/hp2.dsk" >/dev/null 2>&1 && fail "existing output overwritten"
head -c 4000000 /dev/urandom > "$T/junk.dsk"
"$T/dskc" "$T/junk.dsk" >/dev/null 2>&1 && fail "random file accepted"
echo "PASS refusals: volume in use, existing copy, not a Mac disk"
