#!/bin/sh
# run.sh: build and run the shared folder storage test in a scratch folder,
# through the host's own layer (Linux: extfs_unix.cpp; macOS: extfs_macosx.cpp,
# with its own resource forks). Exit status 0 when every check passes.
set -e
here=$(cd "$(dirname "$0")" && pwd); top=$here/../..
out=$(mktemp -d)
# the layer is copied: its own folder's sysdeps.h would come before the stub
cp "$top/BasiliskII/src/Unix/extfs_unix.cpp" "$top/BasiliskII/src/MacOSX/extfs_macosx.cpp" "$out/"
if [ "$(uname)" = Darwin ]; then
  clang++ -std=c++11 -O1 -Wall -Wno-unused-function -Wno-deprecated-declarations -I"$here/stub" \
    -I"$top/BasiliskII/src/include" "$here/test.cpp" "$out/extfs_macosx.cpp" \
    -framework CoreFoundation -o "$out/extfs_ad_test"
else
  g++ -std=c++11 -O1 -Wall -Wno-unused-function -Wno-unused-result -I"$here/stub" \
    -I"$top/BasiliskII/src/include" "$here/test.cpp" "$out/extfs_unix.cpp" \
    -o "$out/extfs_ad_test"
fi
mkdir "$out/root"
"$out/extfs_ad_test" "$out/root"
rm -rf "$out"
