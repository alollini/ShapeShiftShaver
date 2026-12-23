#!/bin/bash
# arm64.sh VERSION [OUTDIR] - the installers of ShapeShiftShaver and Basilisk
# II for 64-bit ARM Linux (Raspberry Pi 5; docs/ports.txt), compiled in a
# temporary copy: the repo's folders stay as they are.
# On the Pi: needs build-essential autoconf automake pkg-config libsdl2-dev
#   libgtk-3-dev libmpfr-dev libgmp-dev.
# On an x86-64 Debian 13 (or its container debian:trixie), once, as root:
#   dpkg --add-architecture arm64 && apt update && apt install autoconf automake \
#     pkg-config crossbuild-essential-arm64 qemu-user-binfmt libglib2.0-dev-bin \
#     libsdl2-dev:arm64 libgtk-3-dev:arm64 libmpfr-dev:arm64 libgmp-dev:arm64
#   (qemu-user-binfmt: configure's small ARM programs run there as on the Pi)
set -e
V=${1:?usage: arm64.sh VERSION [OUTDIR]}
OUT=$(mkdir -p "${2:-.}" && cd "${2:-.}" && pwd)
REPO=$(cd "$(dirname "$0")/../.." && pwd)
H=
if [ "$(uname -m)" != aarch64 ]; then
	H=--host=aarch64-linux-gnu
	export PKG_CONFIG=aarch64-linux-gnu-pkg-config STRIP=aarch64-linux-gnu-strip
	export SDL2_LIB=/usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0
fi
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cd "$REPO"; cp -r BasiliskII SheepShaver tools "$T/"
one()		# folder, a line that configure must have said
{
	cd "$T/$1"
	{ NO_CONFIGURE=1 ./autogen.sh; ./configure $H --with-gtk=gtk3; make -j"$(nproc)"; } > "$T/log" 2>&1 \
		&& grep -q "$2" "$T/log" || { tail -30 "$T/log"; echo "$1: failed"; exit 1; }
}
one SheepShaver/src/Unix "Enable JIT compiler .............. : yes"
one BasiliskII/src/Unix "GTK user interface"
cd "$T"
sh tools/package/linux/make-run.sh "$V" SheepShaver/src/Unix/ShapeShiftShaver "$OUT"
sh tools/package/linux/make-run-b2.sh "$V" BasiliskII/src/Unix/BasiliskII "$OUT"
