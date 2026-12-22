#!/bin/sh
# build-b2.sh [REPO]: cross build of Basilisk II for Windows (r75) from a
# COPY of the repo's BasiliskII folder (WIN/srcb), program copied to
# WIN/runb. Run setup.sh first (same MinGW, SDL2 and header names as build.sh).
# The 68k core's generators (build68k, gencpu) are Windows programs here:
# built with the same MinGW and run under Wine, then make goes on (on real
# Windows, in CI, make runs them itself). 64-bit Windows: interpreter only
# (upstream's configure turns the 68k JIT off there).
WIN=${WIN:-/tmp/win}; REPO=${1:-$(cd "$(dirname "$0")/../../.." && pwd)}; set -e
rm -rf $WIN/srcb && mkdir -p $WIN/srcb $WIN/runb/UNIX && cp -a "$REPO/BasiliskII" $WIN/srcb/
cd $WIN/srcb/BasiliskII/src/Windows && export PATH=$WIN/bin:$PATH
CC="x86_64-w64-mingw32-gcc-posix -I$WIN/inc"; CXX="x86_64-w64-mingw32-g++-posix -I$WIN/inc"
CC="$CC" CXX="$CXX" ../Unix/autogen.sh --host=x86_64-w64-mingw32 --build=x86_64-pc-linux-gnu > $WIN/confb.log 2>&1
mk() { make -j2 HOST_CC="$CC" HOST_CXX="$CXX" HOST_LDFLAGS=-static \
         SDL_CFLAGS="$(sdl2-config --cflags)" SDL_LIBS="$(sdl2-config --libs)" "$@" >> $WIN/makeb.log 2>&1; }
w() { WINEPREFIX=$WIN/prefix WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" XDG_RUNTIME_DIR=/run/user/$(id -u) \
        /usr/lib/wine/wine64 "$@"; }
: > $WIN/makeb.log; mkdir -p obj
mk obj/build68k.exe && w obj/build68k.exe ../uae_cpu/table68k > cpudefs.cpp
mk obj/gencpu.exe && w obj/gencpu.exe
mk
cp BasiliskII.exe "$REPO/BasiliskII/src/SDL/keycodes" "$REPO/BasiliskII/src/SDL/startup_default.wav" $WIN/runb/
cp $WIN/run/*.dll $WIN/runb/ 2>/dev/null || true
echo "built $WIN/runb/BasiliskII.exe"
