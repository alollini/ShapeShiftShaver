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
# 64-bit Windows (0.1.64): the Intel-Mac ops, memory as without address 0,
# cross-built with MinGW and run under Wine (tools/lab/wine):
#   CXX=x86_64-w64-mingw32-g++-posix CC=x86_64-w64-mingw32-gcc-posix \
#   JIT=1 KCFG=config_jit_win ./build.sh SRC OUT     (OUT/probe_kpx.exe ...)
# or on Windows in MSYS2 (CI's windows job): CXX=g++ CC=gcc, the same.
# Haiku x86-64 (r80), in its compiler image (tools/ports/haiku.sh says which):
#   CXX=x86_64-unknown-haiku-g++ CC=x86_64-unknown-haiku-gcc \
#   JIT=1 KCFG=config_jit_haiku ./build.sh SRC OUT   then run there
# Natively on an Apple silicon Mac (CI's macOS job):
#   CXX=clang++ CC=clang KCFG=config_mac_a64 ./build.sh SRC OUT          interpreter
#   CXX=clang++ CC=clang JIT=1 KCFG=config_mac_a64jit ./build.sh SRC OUT  JIT
# The common engine with Ptolemy-Ports (r80) in the JIT's place, Linux x86-64:
#   JIT=1 ENGINE=1 ./build.sh SRC OUT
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
SYS=Unix; LDX=(); X=; LIBS="-lm -lpthread"
[ "$CFG" = config_jit_haiku ] && LIBS=	# both are in its libroot
if [ "$CFG" = config_jit_win ]; then	# Windows sysdeps.h, static program
	SYS=Windows; LDX=(-static); X=.exe; mkdir -p "$OUT/inc"
	# cross build (Linux): MinGW's headers are lower case, the sources say
	# Windows.h... (on Windows itself, MSYS2, the names match anyway)
	case "${CXX:-g++}" in *mingw32-*)
		for h in WS2tcpip.h:ws2tcpip.h WinSock2.h:winsock2.h Windows.h:windows.h; do
			echo "#include <${h#*:}>" > "$OUT/inc/${h%%:*}"; done;;
	esac
fi
INCS=(-I"$HERE" -I"$P" -I"$HERE/stubs" -I"$HERE/$CFG" -I"$OUT" -I"$OUT/inc" -I"$SRC/$SYS" -I"$K" -I"$SRC/kpx_cpu/include"
      -I"$SRC/Unix/dyngen_precompiled" -I"$SRC/CrossPlatform" -I"$SRC/include" -I"$SRC")
FLAGS=(-O2 -std=gnu++14 -fno-strict-aliasing -w -DHAVE_CONFIG_H -DEMU_KHEPERIX)
# JIT=1 KCFG=config_jit_macops: the Intel-Mac ops on Linux (0.1.28). They patch
# 32-bit addresses of gZeroPage/gKernelData into the code: build without PIE so
# those globals sit below 4 GB, as in the macOS app.
[ "$CFG" = config_jit_macops ] && FLAGS+=(-fno-pie) && LDX=(-no-pie)
# KP_CFLAGS / KP_LDFLAGS: extra flags for the C++ parts, e.g. the compiler's
# checkers (0.1.50 audit): KP_CFLAGS="-g -fsanitize=undefined,address"
# KP_LDFLAGS="-fsanitize=undefined,address" ./build.sh SRC OUT
FLAGS+=(${KP_CFLAGS:-}); LDX+=(${KP_LDFLAGS:-})
if [ -f "$SRC/Unix/config.h" ]; then
	mv "$SRC/Unix/config.h" "$SRC/Unix/config.h.hidden-by-test"
	trap 'mv "$SRC/Unix/config.h.hidden-by-test" "$SRC/Unix/config.h"' EXIT
fi
objs=()
if [ "${ENGINE:-0}" = 1 ]; then
	E="${ENGINE_SRC:-$SRC/engine}"; FLAGS+=(-DKP_ENGINE -DSSS_COMMON_ENGINE=1); EF=(-std=gnu11 -O2 -w -DPP_G4)
	EI=(-include "$E/ports/compat/pp_compat.h" -I"$E/ports/compat" -iquote "$E" -iquote "$E/epicycle" -iquote "$E/ports")
	if [ $SYS = Windows ]; then
		EF+=(-D_FILE_OFFSET_BITS=64 -D__USE_MINGW_ANSI_STDIO=1); EI=(-I"$E/ports/compat/win" "${EI[@]}"); LIBS="$LIBS -lws2_32 -liphlpapi"
		${CC:-gcc} "${EF[@]}" -c "$E/ports/compat/win/pp_win.c" -o "$OUT/engine_pp_win.o"; objs+=("$OUT/engine_pp_win.o")
	fi
	for s in "$SRC/engine/common_engine.c" "$E"/ports/{translator,fma-bits,g4,nohv}.c "$E"/epicycle/{interp,mmu,altivec}.c; do
		o="$OUT/engine_$(basename "${s%.c}").o"
		${CC:-gcc} "${EF[@]}" "${EI[@]}" -c "$s" -o "$o"; objs+=("$o")
	done
fi
for s in "$K/cpu/ppc/ppc-cpu.cpp" "$K/cpu/ppc/ppc-decode.cpp" "$K/cpu/ppc/ppc-execute.cpp" \
         "$K/mathlib/ieeefp.cpp" "$K/mathlib/mathlib.cpp" "$K/utils/utils-cpuinfo.cpp" \
         $([ "${JIT:-0}" = 1 ] && echo "$K/cpu/jit/jit-cache.cpp $K/cpu/jit/basic-dyngen.cpp \
           $K/cpu/ppc/ppc-dyngen.cpp $K/cpu/ppc/ppc-jit.cpp $K/cpu/ppc/ppc-translate.cpp"); do
	o="$OUT/$(basename "${s%.cpp}").o"; ${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$s" -o "$o"; objs+=("$o")
done
${CC:-gcc} -O2 -c "$P/probe_core.c" -o "$OUT/probe_core.o"
${CC:-gcc} -O2 -c "$P/cases_data.c" -o "$OUT/cases_data.o"
for t in probe_kpx test_smc test_fpsingle test_fpenabled $([ "${JIT:-0}" = 1 ] && echo bench_kpx bench_bmd test_fpjit test_intjit); do
	${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$HERE/$t.cpp" -o "$OUT/$t.o"
	extra=(); [ $t = probe_kpx ] && extra=("$OUT/probe_core.o" "$OUT/cases_data.o")
	${CXX:-g++} "${LDX[@]}" "${objs[@]}" "$OUT/$t.o" "${extra[@]}" -o "$OUT/$t$X" $LIBS
done
# Loads and stores where no memory is, from compiled code (r86): the program's
# own handler; not on Windows (test_fault has it) nor on Haiku. On a Mac a
# failure here does not stop the rest (never tried on one before r86)
if [ "${JIT:-0}" = 1 ] && [ $SYS = Unix ] && [ "$CFG" != config_jit_haiku ]; then
	${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" "${LDX[@]}" "$HERE/test_jitfault.cpp" "${objs[@]}" -o "$OUT/test_jitfault" $LIBS ||
		[ "$(uname)" = Darwin ]
fi
# Fused multiply-add of mathlib.cpp against the C library (0.1.53): mathlib only
${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" -c "$HERE/test_fma.cpp" -o "$OUT/test_fma.o"
${CXX:-g++} "${LDX[@]}" "$OUT/mathlib.o" "$OUT/test_fma.o" -o "$OUT/test_fma$X" $LIBS
# Flags shared between threads (0.1.50): the real sysdeps.h and spcflags.hpp,
# no CPU core needed
${CXX:-g++} "${FLAGS[@]}" "${INCS[@]}" "${LDX[@]}" "$HERE/test_flags.cpp" -o "$OUT/test_flags$X" $LIBS
# the common engine under interrupts without a pause (r84), and with code that
# is rewritten (r85); not on Windows (mmap)
if [ "${ENGINE:-0}" = 1 ] && [ $SYS = Unix ]; then
	for t in test_engine_irq test_engine_smc; do
		${CC:-gcc} "${EF[@]}" -I"$SRC/engine" "$HERE/$t.c" "$OUT"/engine_*.o -o "$OUT/$t" -lm -lpthread
	done
fi
# faults in compiled code and in the common engine, the program's own handler and memory (r85)
if [ "${ENGINE:-0}" = 1 ]; then
	${CXX:-g++} -std=gnu++14 -O1 -w -DSSS_COMMON_ENGINE=1 -I"$SRC/CrossPlatform" -I"$SRC/include" -I"$SRC/engine" -I"$OUT/inc" "${LDX[@]}" \
		"$HERE/test_fault.cpp" "$OUT"/engine_*.o -o "$OUT/test_fault$X" $LIBS
fi
echo "built $OUT"
