#!/bin/sh
# check.sh PROGRAM: the Intel code must start on macOS 10.13, whatever Xcode
# made it: made for 10.13, and no C++ library routine that r83's programs
# (Xcode 16, run on High Sierra's successors) did not ask for already. Other
# new names are only shown.
here=$(cd "$(dirname "$0")" && pwd)
xcrun vtool -arch x86_64 -show-build "$1" | grep -E "(minos|version) 10\.13$" || { echo "$1: Intel code not for macOS 10.13"; exit 1; }
xcrun vtool -arch arm64 -show-build "$1" | grep -E "minos 11\.0$" || { echo "$1: Apple silicon code not for macOS 11"; exit 1; }
nm -u -arch x86_64 "$1" | awk '{print $NF}' | grep '^_' | LC_ALL=C sort -u > /tmp/oldmac-imports.txt
new=$(LC_ALL=C comm -23 /tmp/oldmac-imports.txt "$here/imports-r83.txt")
[ -z "$new" ] || echo "asked of macOS since r83:" $new
# in the C++ library since its first version (macOS 10.7): Xcode 27 calls them, 16 did not (r89's build on the M4)
known='^__ZNSt3__16localeC1Ev$|^__ZTVNSt3__115basic_streambufIcNS_11char_traitsIcEEEE$'
if echo "$new" | grep -vE "$known" | grep -E '^__Z|^___(cxa|gxx)'; then echo "$1: C++ library routines that an old macOS may lack"; exit 1; fi
exit 0
