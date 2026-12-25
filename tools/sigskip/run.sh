#!/bin/sh
# Wild memory accesses skipped by sigsegv.cpp (test.cpp), for the two programs:
#   sh tools/sigskip/run.sh                                                   this computer
#   CXX="aarch64-linux-gnu-g++ -static" RUN=qemu-aarch64 sh tools/sigskip/run.sh    arm64
set -e
cd "$(dirname "$0")"
out=$(mktemp -d)
for f in SheepShaver BasiliskII; do
	${CXX:-g++} -O1 -w -DSIGSEGV_CPP="\"../../$f/src/CrossPlatform/sigsegv.cpp\"" -o $out/t test.cpp
	echo "$f: $($RUN $out/t)" || { $RUN $out/t; exit 1; }
done
if [ -z "$RUN" ] && [ "$(uname -sm)" = "Linux x86_64" ]; then		# r80: addresses past 4 GB
	${CXX:-g++} -O1 -w -o $out/t carry.cpp && $out/t
fi
rm -rf $out
