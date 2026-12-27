#!/bin/bash
# run.sh [OUT]: builds winkeys_test for Windows and runs it. In MSYS2 on Windows: as it is. Cross (Linux):
#   CXX=x86_64-w64-mingw32-g++-posix SDL_CFLAGS="$(SDL's sdl2-config for MinGW --cflags)" RUN=wine64 ./run.sh
set -e
cd "$(dirname "$0")"; OUT=${1:-/tmp/winkeys}; mkdir -p "$OUT"; S=../../BasiliskII/src
${CXX:-g++} -O2 -Wall -static -DUSE_SDL_VIDEO -DSDL_MAIN_HANDLED -Istub -I$S/include ${SDL_CFLAGS:-$(sdl2-config --cflags)} \
  winkeys_test.cpp -o "$OUT/winkeys_test.exe" -ladvapi32 -luser32
${RUN:-} "$OUT/winkeys_test.exe"
