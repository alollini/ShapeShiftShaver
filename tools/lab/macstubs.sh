#!/bin/bash
# macstubs.sh [FILE.cpp ...]: the C++ files of the two Mac programs read as the
# Mac's compiler reads them, its own parts included (r77): __APPLE__ defined,
# the Mac's config.h, each Xcode project's search paths and macros, SDL
# 2.26.5's headers, for Intel and for Apple silicon, as C++11 and C++14.
# Apple's headers are not here: tools/lab/macstub holds just the names and
# types our code uses, declared by hand. So: spelling, types, missing includes,
# a wrong #if are found; a declaration of ours that differs from Apple's is not.
# Why: the Mac is built only at a publication (macsyntax.sh's reason too; that
# one reads the shared parts, with the Mac's C++ library). Of the Objective-C
# files only utils_macosx.mm is read (r79). Needs clang and g++-aarch64-linux-gnu; two minutes.
set -u
REPO=$(cd "$(dirname "$0")/../.." && pwd); cd "$REPO" || exit 2
SDLV=2.26.5
SDLH=${SDLH:-/tmp/sdl-$SDLV/SDL2-$SDLV/include}		# macsyntax.sh fetches them
[ -f "$SDLH/SDL.h" ] || { echo "SDL $SDLV headers not in $SDLH: run tools/lab/macsyntax.sh once"; exit 2; }
S=SheepShaver/src; B=BasiliskII/src
inS="-I$S/MacOSX/config -I$S/Unix -I$S/MacOSX/Launcher -I$S/kpx_cpu/src -I$S/kpx_cpu/include -I$S/include \
	-I$S/CrossPlatform -I$S/Unix/dyngen_precompiled -I$S/MacOSX -I$S/slirp -DENABLE_MACOSX_ETHERHELPER"
inB="-I$B/MacOSX -I$B/Unix -I$B/include -I$B/CrossPlatform -I$B/uae_cpu -I$B/SDL -I$B/slirp -DUSE_XCODE=1 -D__MACOSX__=1"

files()		# project, folders its files are in
{
	local p=$1 b d; shift
	for b in $(grep -o "/\* [A-Za-z0-9_.+-]*\.cpp in Sources \*/" "$p" | awk '{print $2}' | sort -u); do
		for d in "$@"; do [ -f $d/$b ] && { echo $d/$b; break; }; done
	done
}
n=0 bad=0
check()		# compiler flags, files
{
	local in=$1 f t std lib r oc; shift
	for f in "$@"; do
		n=$((n + 1))
		oc=""; [ "${f%.mm}" != "$f" ] && oc="-x objective-c++ -fobjc-runtime=macosx-10.13 -fconstant-string-class=NSConstantString -Werror=objc-method-access"
		for t in x86_64-linux-gnu aarch64-linux-gnu; do
			lib=""		# the system's C++ library: libc++ here wants Apple's own C headers
			[ $t = aarch64-linux-gnu ] && lib="-isystem /usr/aarch64-linux-gnu/include"
			for std in gnu++11 gnu++14; do
				r=$(clang++ --target=$t $lib -fblocks -fsyntax-only -std=$std -ferror-limit=8 -Wno-everything \
					-U__linux__ -U__linux -Ulinux -D__APPLE__=1 -D__MACH__=1 -DHAVE_CONFIG_H -DDATADIR= \
					-D_GNU_SOURCE=1 -D_THREAD_SAFE -D_REENTRANT -DBINCUE=1 -DUSE_SDL_AUDIO=1 \
					-include limits.h -include cstdlib -include mac_first.h -Itools/lab/macstub -I"$SDLH" $in $oc $f 2>&1 | grep "error:")
				[ -n "$r" ] && { echo "$f ($t, $std)"; echo "$r"; bad=$((bad + 1)); break 2; }
			done
		done
	done
}
if [ $# -gt 0 ]; then
	for f in "$@"; do case $f in *BasiliskII/src/MacOSX/*|*BasiliskII/src/Unix/*) check "$inB" $f;; *) check "$inS" $f;; esac; done
else
	check "$inS" $(files $S/MacOSX/SheepShaver_Xcode8.xcodeproj/project.pbxproj $S $S/Unix $S/MacOSX $S/CrossPlatform \
		$S/kpx_cpu $S/kpx_cpu/src/cpu/ppc $S/kpx_cpu/src/cpu/jit $S/kpx_cpu/src/mathlib $S/kpx_cpu/src/utils $B/SDL $B $B/dummy) \
		$S/MacOSX/utils_macosx.mm
	check "$inB" $(files $B/MacOSX/BasiliskII.xcodeproj/project.pbxproj $B $B/Unix $B/MacOSX $B/CrossPlatform $B/SDL \
		$B/dummy $B/uae_cpu) $B/MacOSX/utils_macosx.mm
fi
echo "$n files, $bad with errors"
[ $bad -eq 0 ]
