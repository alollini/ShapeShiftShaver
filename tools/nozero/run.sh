#!/bin/sh
# run.sh UNIX_DIR: the fault handler test of the engine without address 0.
# UNIX_DIR = a SheepShaver/src/Unix tree configured with --enable-nozero.
set -e
U=$(cd "$1" && pwd); HERE=$(cd "$(dirname "$0")" && pwd); S=$U/..
grep -q "define SSS_NOZERO 1" "$U/config.h"
T=$(mktemp -d)
g++ -O1 -DHAVE_CONFIG_H -I"$U" -I"$S/CrossPlatform" -I"$S/include" \
	"$HERE/test_lowmem.cpp" "$S/CrossPlatform/sigsegv.cpp" -o "$T/test_lowmem"
"$T/test_lowmem"
rm -rf "$T"
