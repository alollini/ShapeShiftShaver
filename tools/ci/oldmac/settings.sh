#!/bin/sh
# What to add to xcodebuild's line, one per line: nothing with an Xcode that
# still takes macOS 10.13 (16, 26: GitHub's machines); with a newer one (27,
# Alex's M4) its own oldest target, and our "clang" that puts ours back.
here=$(cd "$(dirname "$0")" && pwd)
min=$(plutil -extract SupportedTargets.macosx.MinimumDeploymentTarget raw "$(xcrun --sdk macosx --show-sdk-path)/SDKSettings.json" 2> /dev/null)
case $min in
''|10.*) ;;
*[!0-9.]*) ;;
*)	echo "MACOSX_DEPLOYMENT_TARGET=$min"
	echo "CC=$here/clang"
	echo "CXX=$here/clang++"
	echo "CPLUSPLUS=$here/clang++"
	echo "LD=$here/clang"
	echo "LDPLUSPLUS=$here/clang++"
	echo "CLANG_ENABLE_EXPLICIT_MODULES=NO" ;;
esac
exit 0
