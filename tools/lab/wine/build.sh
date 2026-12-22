#!/bin/sh
# build.sh [REPO [configure options]]: cross build of the Windows version from
# a COPY of the repo (WIN/src), program copied to WIN/run. Run setup.sh first.
WIN=${WIN:-/tmp/win}; REPO=${1:-$(cd "$(dirname "$0")/../../.." && pwd)}; set -e
rm -rf $WIN/src && cp -a "$REPO" $WIN/src
cd $WIN/src/SheepShaver && make links > /dev/null
cd src/Windows && export PATH=$WIN/bin:$PATH
# WIN/inc: Windows header names in mixed case (MSYS2 does not care); given
# with the compiler, so configure's own flags (JIT, SSS_NOZERO) stay.
# Extra configure options after REPO (e.g. --disable-jit: the 0.1.63 engine)
if [ $# -gt 0 ]; then shift; fi
CC="x86_64-w64-mingw32-gcc-posix -I$WIN/inc" CXX="x86_64-w64-mingw32-g++-posix -I$WIN/inc" \
  ../Unix/autogen.sh --host=x86_64-w64-mingw32 --build=x86_64-pc-linux-gnu "$@" > $WIN/conf.log 2>&1
make -j2 SDL_CFLAGS="$(sdl2-config --cflags)" SDL_LIBS="$(sdl2-config --libs)" > $WIN/make.log 2>&1
cp ShapeShiftShaver.exe $WIN/src/BasiliskII/src/SDL/keycodes $WIN/src/BasiliskII/src/SDL/startup_default.wav $WIN/run/
echo "built $WIN/run/ShapeShiftShaver.exe"
