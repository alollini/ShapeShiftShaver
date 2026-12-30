#!/bin/sh
# plist.sh APP: "macOS 10.13 or later" again in the app's Info.plist. Xcode 27
# writes its own oldest target there (12.0: "setting to '12.0'"), and an older
# macOS would refuse to open the app. Nothing to do after Xcode 16 or 26.
P="$1/Contents/Info.plist"
now=$(plutil -extract LSMinimumSystemVersion raw "$P" 2> /dev/null) || exit 0	# not said: any macOS
[ "$now" = 10.13 ] && exit 0
plutil -replace LSMinimumSystemVersion -string 10.13 "$P" || exit 1
codesign --force --sign - --preserve-metadata=entitlements,flags,identifier "$1"	# ad-hoc, as Xcode did: the seal covers Info.plist
