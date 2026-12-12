#!/bin/sh
# build.sh [REPO]: cross build of the Windows version from a COPY of the repo
# (WIN/src), program copied to WIN/run. Run setup.sh first.
WIN=${WIN:-/tmp/win}; REPO=${1:-$(cd "$(dirname "$0")/../../.." && pwd)}; set -e
rm -rf $WIN/src && cp -a "$REPO" $WIN/src
cd $WIN/src/SheepShaver && make links > /dev/null
cd src/Windows && export PATH=$WIN/bin:$PATH
CC=x86_64-w64-mingw32-gcc-posix CXX=x86_64-w64-mingw32-g++-posix \
  ../Unix/autogen.sh --host=x86_64-w64-mingw32 --build=x86_64-pc-linux-gnu > $WIN/conf.log 2>&1
make -j2 CPPFLAGS="-I../kpx_cpu/include -I../kpx_cpu/src -I../include -I. -I../slirp -I$WIN/inc" \
  SDL_CFLAGS="$(sdl2-config --cflags)" SDL_LIBS="$(sdl2-config --libs)" > $WIN/make.log 2>&1
cp ShapeShiftShaver.exe $WIN/src/BasiliskII/src/SDL/keycodes $WIN/run/
echo "built $WIN/run/ShapeShiftShaver.exe"
