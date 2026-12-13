#!/bin/bash
# build.sh SRC OUT - build probe_kpx (ShapeShift Probe on the emulator's CPU
# core, 17,464 cases in a second) and test_smc against SheepShaver/src tree SRC.
# JIT=1 ./build.sh SRC OUT: the same through the x86-64 JIT (Linux precompiled
# ops), plus bench_kpx (speed: interp / exact / fast).
# Linux. Cross-build for arm64 (same results as the M4 build) and run in qemu:
#   CXX="clang++ --target=aarch64-linux-gnu --gcc-toolchain=/usr -static" \
#   CC="clang --target=aarch64-linux-gnu --gcc-toolchain=/usr" ./build.sh SRC OUT
#   qemu-aarch64 OUT/probe_kpx range > result.txt
# Our arm64 JIT (PocketShaver's ops, Mac memory at the macOS app's offset):
#   JIT=1 KCFG=config_a64jit_sss ./build.sh SRC OUT    (arm64 CXX/CC above, qemu)
# The Intel-Mac ops (low memory redirected) on Linux x86-64:
#   JIT=1 KCFG=config_jit_macops ./build.sh SRC OUT
# Natively on an Apple silicon Mac (CI's macOS job):
#   CXX=clang++ CC=clang KCFG=config_mac_a64 ./build.sh SRC OUT          interpreter
#   CXX=clang++ CC=clang JIT=1 KCFG=config_mac_a64jit ./build.sh SRC OUT  JIT
# Another tree (PocketShaver's SheepShaver/src), same arm64 CXX/CC as above:
#   KCFG=config_a64 ./build.sh PS_SRC OUT            its interpreter
#   JIT=1 KCFG=config_a64jit ./build.sh PS_SRC OUT   its arm64 JIT (bench_kpx
#   fails to link there: it is ours only; probe_kpx and test_smc are built)
set -e
HERE=$(cd "$(dirname "$0")" && pwd); P="$HERE/../probe"
SRC=$(cd "$1" && pwd); OUT=$2; K="$SRC/kpx_cpu/src"; mkdir -p "$OUT"
[ -f "$P/cases_data.c" ] || python3 "$P/gen_cases.py" "$P"
python3 -I "$HERE/gen_table.py" "$K/cpu/ppc/ppc-decode.cpp" "$OUT/vec_table.inc"
# JIT=1: x86-64 JIT with the precompiled Linux ops (same engine as the Intel builds)
CFG=config; [ "${JIT:-0}" = 1 ] && CFG=config_jit
CFG=${KCFG:-$CFG}		# KCFG=config_a64jit: PocketShaver arm64 JIT (MEM_BULK)
INCS=(-I"$HERE" -I"$P" -I"$HERE/stubs" -I"$HERE/$CFG" -I"$OUT" -I"$SRC/Unix" -I"$K" -I"$SRC/kpx_cpu/include"
      -I"$SRC/Unix/dyngen_precompiled" -I"$SRC/CrossPlatform" -I"$SRC/include" -I"$SRC")
FLAGS=(-O2 -std=gnu++14 -fno-strict-aliasing -w -DHAVE_CONFIG_H -DEMU_KHEPERIX)
# JIT=1 KCFG=config_jit_macops: the Intel-Mac ops on Linux (0.1.28). They patch
# 32-bit addresses of gZeroPage/gKernelData into the code: build without PIE so
# those globals sit below 4 GB, as in the macOS app.
LDX=(); [ "$CFG" = config_jit_macops ] && FLAGS+=(-fno-pie) && LDX=(-no-pie)
# KP_CFLAGS / KP_LDFLAGS: extra flags for the C++ parts, e.g. the compiler's
# checkers (0.1.50 audit): KP_CFLAGS="-g -fsanitize=undefined,address"
# KP_LDFLAGS="-fsanitize=undefined,address" ./build.sh SRC OUT
FLAGS+=(${KP_CFLAGS:-}); LDX+=(${KP_LDFLAGS:-})
if [ -f "$SRC/Unix/config.h" ]; then
	mv "$SRC/Unix/config.h" "$SRC/Unix/config.h.hidden-by-test"
	trap 'mv "$SRC/Unix/config.h.hidden-by-test" "$SRC/Unix/config.h"' EXIT
fi
objs=()
for s in "$K/cpu/ppc/ppc-cpu.cpp" "$K/cpu/ppc/ppc-decode.cpp" "$K/cpu/ppc/ppc-execute.cpp" \
         "$K/mathlib/ieeefp.cpp" "$K/mathlib/mathlib.cpp" "$K/utils/utils-cpuinfo.cpp" \
         $([ "${JIT:-0}" = 1 ] && echo "$K/cpu/jit/jit-cache.cpp $K/cpu/jit/basic-dyngen.cpp \
           $K/cpu/ppc/ppc-dyngen.cpp $K/cpu/ppc/ppc-jit.cpp $K/cpu/ppc/ppc-translate.cpp"); do
	o="$OUT/$(basename "${s%.cpp}").o"; ${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$s" -o "$o"; objs+=("$o")
done
${CC:-gcc} -O2 -c "$P/probe_core.c" -o "$OUT/probe_core.o"
${CC:-gcc} -O2 -c "$P/cases_data.c" -o "$OUT/cases_data.o"
for t in probe_kpx test_smc test_fpsingle $([ "${JIT:-0}" = 1 ] && echo bench_kpx bench_bmd test_fpjit test_intjit); do
	${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$HERE/$t.cpp" -o "$OUT/$t.o"
	extra=(); [ $t = probe_kpx ] && extra=("$OUT/probe_core.o" "$OUT/cases_data.o")
	${CXX:-g++} "${LDX[@]}" "${objs[@]}" "$OUT/$t.o" "${extra[@]}" -o "$OUT/$t" -lm -lpthread
done
# Fused multiply-add of mathlib.cpp against the C library (0.1.53): mathlib only
${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$HERE/test_fma.cpp" -o "$OUT/test_fma.o"
${CXX:-g++} "${LDX[@]}" "$OUT/mathlib.o" "$OUT/test_fma.o" -o "$OUT/test_fma" -lm
# Flags shared between threads (0.1.50): the real sysdeps.h and spcflags.hpp,
# no CPU core needed
${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" "${LDX[@]}" "$HERE/test_flags.cpp" -o "$OUT/test_flags" -lpthread
echo "built $OUT"
