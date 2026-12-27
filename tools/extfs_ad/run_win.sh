#!/bin/sh
# run_win.sh: build and run win_files.cpp, the shared folder's file calls on
# Windows. In MSYS2: sh run_win.sh. On Linux, with MinGW and Wine:
#   CXX=x86_64-w64-mingw32-g++-posix WINDRES=x86_64-w64-mingw32-windres RUN=wine64 LC_ALL=C.UTF-8 sh run_win.sh
# Exit status 0 when every check passes.
set -e
here=$(cd "$(dirname "$0")" && pwd); top=$here/../..
out=$(mktemp -d)
# copied: their own folder's sysdeps.h would come before the stub
for f in posix_emu.cpp posix_emu.h extfs_windows.cpp util_windows.cpp util_windows.h; do
  cp "$top/BasiliskII/src/Windows/$f" "$out/"
done
(cd "$here" && ${WINDRES:-windres} win_acp.rc -O coff -o "$out/acp.o")	# the program's manifest: UTF-8 names
${CXX:-g++} -std=gnu++14 -O1 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unknown-pragmas -static -I"$here/stub" -I"$out" \
  -I"$top/BasiliskII/src/include" "$here/win_files.cpp" "$out/posix_emu.cpp" "$out/extfs_windows.cpp" \
  "$out/util_windows.cpp" "$out/acp.o" -o "$out/win_files.exe"
$RUN "$out/win_files.exe"
# "._" files left alone (extfs_alone.h, r83): in the working folder, a name both sides know
${CXX:-g++} -std=gnu++14 -O1 -Wall -Wno-unknown-pragmas -static -I"$here/stub" -I"$top/BasiliskII/src/include" "$here/alone_test.cpp" \
  "$out/acp.o" -o "$out/alone_test.exe"
(cd "$out" && mkdir alone && $RUN ./alone_test.exe alone)
rm -rf "$out"
