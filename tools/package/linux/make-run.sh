#!/bin/sh
# make-run.sh VERSION BINARY OUTDIR [NOZERO_BINARY] - build the Linux
# self-installer ShapeShiftShaver-VERSION-linux-x86_64.run (no sudo to
# install; bundles SDL2). NOZERO_BINARY (0.1.31): the engine built with
# --enable-nozero, installed as ShapeShiftShaver-nozero next to the other;
# ShapeShiftShaver hands over to it when the computer refuses address 0.
# A 64-bit ARM program (Raspberry Pi 5) makes ...-linux-arm64.run; it needs no
# second engine. Made on another kind of computer: STRIP=aarch64-linux-gnu-strip
# SDL2_LIB=/usr/lib/aarch64-linux-gnu/libSDL2-2.0.so.0 before the command.
set -e
V=$1; BIN=$2; OUT=${3:-.}; NZ=$4
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$HERE/../../..
. "$HERE/arch.sh"
T=$(mktemp -d); P=$T/payload; mkdir -p "$P/lib"
cp "$BIN" "$P/ShapeShiftShaver"; ${STRIP:-strip} "$P/ShapeShiftShaver"
if [ -n "$NZ" ]; then cp "$NZ" "$P/ShapeShiftShaver-nozero"; ${STRIP:-strip} "$P/ShapeShiftShaver-nozero"; fi
SDL=${SDL2_LIB:-$(ldd "$BIN" | awk '/libSDL2-2.0.so.0/ {print $3}')}
[ -n "$SDL" ] && cp -L "$SDL" "$P/lib/libSDL2-2.0.so.0"
cp "$HERE/shapeshiftshaver.png" "$REPO/BasiliskII/src/SDL/keycodes" "$REPO/BasiliskII/src/SDL/startup_default.wav" "$P/"
arch_text < "$HERE/README.txt" > "$P/README.txt"
[ -n "$NZ" ] || sed -i '/and ShapeShiftShaver-nozero/,/a little slower/d' "$P/README.txt"
tar czf "$T/payload.tgz" -C "$P" .
RUN="$OUT/ShapeShiftShaver-$V-linux-$ARCH.run"
arch_text < "$HERE/header.sh" | cat - "$T/payload.tgz" > "$RUN"
chmod +x "$RUN"; rm -rf "$T"; echo "$RUN"
