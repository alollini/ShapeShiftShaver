#!/bin/bash
# arm64_gate.sh - the PowerPC core and its arm64 JIT, compiled here by GCC as
# in the Raspberry Pi's program, against the real G4 (0 differences allowed).
# On an ARM computer; elsewhere with a cross compiler and RUN=qemu-aarch64:
#   CXX="aarch64-linux-gnu-g++ -static" CC=aarch64-linux-gnu-gcc RUN=qemu-aarch64
set -e
cd "$(dirname "$0")/../kprobe"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
JIT=1 KCFG=config_a64jit_sss ./build.sh ../../SheepShaver/src "$T"
for t in test_smc "test_flags 2000000" "test_fpjit 20000" "test_intjit 50000" test_jitfault; do $RUN "$T"/$t; done
KP_ENABLE=1 $RUN "$T/test_fpjit" 20000
KP_MIX=1 $RUN "$T/test_intjit" 20000
KP_JIT_THRESHOLD=2 KP_REPS=4 $RUN "$T/test_intjit" 10000 2
$RUN "$T/test_fpenabled" < g4_fpenabled.txt
G4=../probe/results/G4-7455-867MHz-MDD-MacOS-9.2.2-native-probe1.4.txt
for n in 0 3; do					# all compiled at once; compiled when hot
	KP_JIT_THRESHOLD=$n $RUN "$T/probe_kpx" range > "$T/jit$n.txt"
	python3 ../probe/compare.py $G4 "$T/jit$n.txt" -o "$T/report.txt" > /dev/null
	line=$(grep '^different' "$T/report.txt"); echo "$line"
	case $line in
	"different: 0 RESULT VALUES, 0 status flags only, 0 undefined"*) ;;	# (then: noise of the G4's own run)
	*) echo "arm64 gate: not the G4's results"; exit 1;;
	esac
done
echo "arm64 JIT = the G4"
# Basilisk II's exact 68k FPU (r86): its quick path against MPFR itself
if [ -f /usr/include/mpfr.h ] && [ -z "$RUN" ]; then
	B=../../BasiliskII/src
	${CXX:-g++} -O2 -fwrapv -fno-strict-aliasing -w -DHAVE_CONFIG_H -DDIRECT_ADDRESSING=1 -DFPU_MPFR -Iconfig -I$B/Unix -I$B/include \
		-I$B/uae_cpu_2021 -I$B/CrossPlatform test_fpmpfr.cpp -o "$T/test_fpmpfr" -lmpfr -lgmp
	"$T/test_fpmpfr" 2000
fi
