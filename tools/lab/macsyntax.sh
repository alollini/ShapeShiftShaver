#!/bin/bash
# macsyntax.sh TREE [FILE.cpp ...]: the C++ files the Mac build compiles too,
# read the way Xcode reads them as far as a Linux machine can (r72).
# Why: since the lean CI (17 Dec) the Mac program is built only when a
# version is published; a mistake only the Mac's compiler sees then costs
# Alex a failed publication.
# What it does: every .cpp of TREE's Makefile that the Xcode project names
# (or the FILEs given), through clang++ with libc++, as C++11 and as C++14
# (the project names no standard; its lambdas and constexpr say 11 at least,
# std::unary_function in kpx_cpu says less than 17), with the headers of SDL
# 2.26.5 (the Mac's, the oldest of the three builds) and rave_host's Mac-only
# code switched on (RAVE_HOST_CGL). Syntax only: no header of macOS is here,
# Objective-C files and macOS-only files are not read.
# TREE: a configured Linux tree, a COPY of the repo (SheepShaver/src/Unix of
# it, with its Makefile). Needs clang and libc++-dev (apt-get install clang
# libc++-dev libc++abi-dev), and the network once for SDL's headers.
set -u
TREE=${1:?"usage: macsyntax.sh TREE [FILE.cpp ...]"}; shift
REPO=$(cd "$(dirname "$0")/../.." && pwd)
SDLV=2.26.5
SDLH=${SDLH:-/tmp/sdl-$SDLV/SDL2-$SDLV/include}
if [ ! -f "$SDLH/SDL.h" ]; then
	mkdir -p /tmp/sdl-$SDLV && cd /tmp/sdl-$SDLV || exit 2
	curl -sLf -o sdl.tgz https://github.com/libsdl-org/SDL/releases/download/release-$SDLV/SDL2-$SDLV.tar.gz \
		&& tar xzf sdl.tgz SDL2-$SDLV/include || { echo "SDL $SDLV headers: not had"; exit 2; }
fi
XC=$(grep -o "/\* [A-Za-z0-9_.+-]* in Sources \*/" "$REPO/SheepShaver/src/MacOSX/SheepShaver_Xcode8.xcodeproj/project.pbxproj" \
	| sed 's|/\* ||; s| in Sources \*/||' | sort -u)
cd "$TREE" || exit 2
bad=0 seen=0
while IFS= read -r CMD; do
	f=$(echo "$CMD" | awk '{for (i = 1; i <= NF; i++) if ($i ~ /\.cpp$/) print $i}')
	b=$(basename "$f")
	if [ $# -gt 0 ]; then
		case " $* " in *" $b "*) ;; *) continue;; esac
	else
		echo "$XC" | grep -qx "$b" || continue
	fi
	seen=$((seen + 1))
	for std in gnu++11 gnu++14; do
		C=$(echo "$CMD" | sed -E "s/^[a-z+]+ /clang++ -stdlib=libc++ -std=$std -DRAVE_HOST_CGL=1 -Wno-everything -fsyntax-only /; s/ -o [^ ]+//; s|-I/usr/include/SDL2|-I$SDLH|g")
		out=$(eval "$C" 2>&1 | grep " error: ")
		if [ -n "$out" ]; then
			bad=$((bad + 1))
			echo "$b ($std): $(echo "$out" | wc -l) error(s)"
			echo "$out" | head -5 | cut -c1-200
		fi
	done
done < <(make -n -B 2> /dev/null | grep -E "^(g\+\+|c\+\+|clang\+\+) .*\.cpp")
echo "$seen file(s) read as C++11 and C++14 with libc++ and SDL $SDLV: $bad with errors"
[ "$bad" = 0 ] && [ "$seen" != 0 ]
