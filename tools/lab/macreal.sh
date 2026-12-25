#!/bin/bash
# macreal.sh [FILE ...]: ShapeShiftShaver's Mac program compiled for real, as
# far as a Linux machine can (r80). The compiler is zig's clang: its package
# (pip, 80 MB) carries Apple's own C headers and libc++, so what macstubs.sh
# can only spell is compiled here, for Intel (10.13) and Apple silicon (11.0),
# down to the machine code. The frameworks are not in it: Cocoa, IOKit,
# CoreFoundation and Metal are the names of tools/lab/macstub.
# Then the linker's question: the names that no file of the project has. What
# is left must be the system's or SDL's (looked at by eye; the Objective-C
# files are not compiled, but utils_macosx.mm).
# Why: the Mac is built only at a publication. Ten minutes, two processors.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); cd "$REPO" || exit 2
Z=${ZIG:-/tmp/zig/ziglang/zig} O=${OUT:-/tmp/zig/obj}
[ -x "$Z" ] || pip install --break-system-packages --no-deps --target "$(dirname "$(dirname "$Z")")" ziglang==0.13.0 > /dev/null || exit 2
export ZIG_GLOBAL_CACHE_DIR=/tmp/zig/cache ZIG_LOCAL_CACHE_DIR=/tmp/zig/cache
SDLH=${SDLH:-/tmp/sdl-2.26.5/SDL2-2.26.5/include}
[ -f "$SDLH/SDL.h" ] || { echo "SDL 2.26.5's headers not in $SDLH: run tools/lab/macsyntax.sh once"; exit 2; }
S=SheepShaver/src B=BasiliskII/src P=SheepShaver/src/MacOSX/SheepShaver_Xcode8.xcodeproj/project.pbxproj
mkdir -p $O/stub $O/x86_64 $O/aarch64
for f in Cocoa CoreFoundation IOKit Metal; do ln -sfn "$REPO/tools/lab/macstub/$f" $O/stub/$f; done
# what zig left out of Apple's headers: the kernel's from Apple's published sources, two by hand
A=$(dirname "$(dirname "$Z")")/apple
if [ ! -f $A/util.h ]; then
	mkdir -p $A/sys $A/net $A/mach
	for f in sys/disk.h sys/xattr.h net/bpf.h; do
		curl -sSf -o $A/$f https://raw.githubusercontent.com/apple-oss-distributions/xnu/main/bsd/$f || exit 2; done
	cp tools/lab/macstub/mach/mach_vm.h $A/mach/
	printf '#define SYS_getxattr 234\n#define SYS_setxattr 236\n#define SYS_removexattr 238\n' > $A/sys/syscall.h
	echo 'struct termios; struct winsize; int openpty(int *, int *, char *, struct termios *, struct winsize *);' > $A/util.h
fi
INC="-I$S/MacOSX/config -I$S/Unix -I$S/MacOSX/Launcher -I$S/kpx_cpu/src -I$S/kpx_cpu/include -I$S/include -I$S/CrossPlatform \
 -I$S/Unix/dyngen_precompiled -I$S/MacOSX -I$S/slirp -I$O/stub -I$SDLH -idirafter $A"
DEF="-DENABLE_MACOSX_ETHERHELPER -DHAVE_CONFIG_H -DDATADIR= -D_GNU_SOURCE=1 -D_THREAD_SAFE -D_REENTRANT -DBINCUE=1 -DUSE_SDL_AUDIO=1"

one()		# file, architecture
{
	local f=$1 a=$2 t o=$O/$2/$(basename "$1").o x="" own=""
	[ $a = x86_64 ] && t=x86_64-macos.10.13 || t=aarch64-macos.11.0
	case $f in
	*/engine/mac/*) own="-std=gnu11 -DPP_G4 -D_DARWIN_C_SOURCE -iquote $S/engine -iquote $S/engine/epicycle -iquote $S/engine/ports";;
	*.c) own="-std=gnu11";;
	*.mm) x="-x objective-c++"; own="-std=gnu++11 -fblocks";;
	*) own="-std=gnu++11 -fblocks";;
	esac
	local cc=c++; case $f in *.c) cc=cc;; esac
	rm -f $o
	"$Z" $cc -target $t -O1 -w -fno-sanitize=all $DEF $INC $own $x -c "$f" -o $o > $o.txt 2>&1 || { echo "FAIL $a $f"; grep -m3 "error" $o.txt; }
}
export -f one; export Z O S B INC DEF REPO
if [ $# -gt 0 ]; then L=$(printf '%s\n' "$@"); else
	L=$(for b in $(grep -o "/\* [A-Za-z0-9_.+-]* in Sources \*/" $P | awk '{print $2}' | sort -u); do
		case $b in *.c|*.cpp|utils_macosx.mm) ;; *) echo "not compiled: $b" >&2; continue;; esac
		F=""; for d in $S $S/Unix $S/MacOSX $S/MacOSX/Launcher $S/CrossPlatform $S/kpx_cpu $S/kpx_cpu/src/cpu/ppc $S/kpx_cpu/src/cpu/jit \
			$S/kpx_cpu/src/mathlib $S/kpx_cpu/src/utils $S/engine/mac $S/hote_web $S/slirp $S/SDL $B/SDL $B $B/dummy $B/slirp; do
			[ -f $d/$b ] && { F=$d/$b; break; }; done
		[ -n "$F" ] && echo $F || echo "not found: $b" >&2; done); fi
echo "$(echo "$L" | wc -l) files"
for f in $L; do echo "$f x86_64"; echo "$f aarch64"; done | xargs -P 2 -L 1 bash -c 'one $0 $1'
[ $# -gt 0 ] && exit
for a in x86_64 aarch64; do
	llvm-nm --defined-only --extern-only $O/$a/*.o 2> /dev/null | awk 'NF == 3 {print $3}' | sort > $O/$a.has
	llvm-nm -m --defined-only --extern-only $O/$a/*.o 2> /dev/null | grep -v " weak " | awk 'NF > 3 {print $NF}' | sort | uniq -d > $O/$a.twice
	llvm-nm --undefined-only $O/$a/*.o 2> /dev/null | awk '{print $NF}' | sort -u > $O/$a.asks
	echo "$a: $(ls $O/$a/*.o | wc -l) files compiled; names nobody here has: $(comm -13 <(sort -u $O/$a.has) $O/$a.asks | tee $O/$a.left | wc -l) ($O/$a.left)"
	head -5 $O/$a.twice | sed "s/^/$a: twice: /"
done
