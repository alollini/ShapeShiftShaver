#!/bin/sh
# version.sh: the version as in the names of the downloads (r80, 0.1.67),
# from SheepShaver/src/MacOSX/Info.plist.in ("80" there: digits only)
V=$(grep -A1 CFBundleShortVersionString "$(dirname "$0")/../../SheepShaver/src/MacOSX/Info.plist.in" |
	sed -n 's/.*<string>\(.*\)<\/string>.*/\1/p')
case $V in *.*) echo "$V";; ?*) echo "r$V";; *) exit 1;; esac
