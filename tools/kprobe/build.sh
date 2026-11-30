#!/bin/bash
# build.sh SRC OUT - build probe_kpx (ShapeShift Probe on the emulator's CPU
# core, 16,200 cases in a second) and test_smc against SheepShaver/src tree SRC.
# Linux. Cross-build for arm64 (same results as the M4 build) and run in qemu:
#   CXX="clang++ --target=aarch64-linux-gnu --gcc-toolchain=/usr -static" \
#   CC="clang --target=aarch64-linux-gnu --gcc-toolchain=/usr" ./build.sh SRC OUT
#   qemu-aarch64 OUT/probe_kpx range > result.txt
set -e
HERE=$(cd "$(dirname "$0")" && pwd); P="$HERE/../probe"
SRC=$(cd "$1" && pwd); OUT=$2; K="$SRC/kpx_cpu/src"; mkdir -p "$OUT"
[ -f "$P/cases_data.c" ] || python3 "$P/gen_cases.py" "$P"
python3 -I "$HERE/gen_table.py" "$K/cpu/ppc/ppc-decode.cpp" "$OUT/vec_table.inc"
INCS=(-I"$HERE" -I"$P" -I"$HERE/stubs" -I"$HERE/config" -I"$OUT" -I"$SRC/Unix" -I"$K" -I"$SRC/kpx_cpu/include"
      -I"$SRC/Unix/dyngen_precompiled" -I"$SRC/CrossPlatform" -I"$SRC/include" -I"$SRC")
FLAGS=(-O2 -std=gnu++14 -fno-strict-aliasing -w -DHAVE_CONFIG_H -DEMU_KHEPERIX)
if [ -f "$SRC/Unix/config.h" ]; then
	mv "$SRC/Unix/config.h" "$SRC/Unix/config.h.hidden-by-test"
	trap 'mv "$SRC/Unix/config.h.hidden-by-test" "$SRC/Unix/config.h"' EXIT
fi
objs=()
for s in "$K/cpu/ppc/ppc-cpu.cpp" "$K/cpu/ppc/ppc-decode.cpp" "$K/cpu/ppc/ppc-execute.cpp" \
         "$K/mathlib/ieeefp.cpp" "$K/mathlib/mathlib.cpp" "$K/utils/utils-cpuinfo.cpp"; do
	o="$OUT/$(basename "${s%.cpp}").o"; ${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$s" -o "$o"; objs+=("$o")
done
${CC:-gcc} -O2 -c "$P/probe_core.c" -o "$OUT/probe_core.o"
${CC:-gcc} -O2 -c "$P/cases_data.c" -o "$OUT/cases_data.o"
for t in probe_kpx test_smc; do
	${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$HERE/$t.cpp" -o "$OUT/$t.o"
	extra=(); [ $t = probe_kpx ] && extra=("$OUT/probe_core.o" "$OUT/cases_data.o")
	${CXX:-g++} "${objs[@]}" "$OUT/$t.o" "${extra[@]}" -o "$OUT/$t" -lm -lpthread
done
echo "built $OUT"
