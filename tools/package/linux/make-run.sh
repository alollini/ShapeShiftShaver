#!/bin/sh
# make-run.sh VERSION BINARY OUTDIR [NOZERO_BINARY] - build the Linux
# self-installer ShapeShiftShaver-VERSION-linux-x86_64.run (no sudo to
# install; bundles SDL2). NOZERO_BINARY (0.1.31): the engine built with
# --enable-nozero, installed as ShapeShiftShaver-nozero next to the other;
# ShapeShiftShaver hands over to it when the computer refuses address 0.
set -e
V=$1; BIN=$2; OUT=${3:-.}; NZ=$4
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$HERE/../../..
T=$(mktemp -d); P=$T/payload; mkdir -p "$P/lib"
cp "$BIN" "$P/ShapeShiftShaver"; strip "$P/ShapeShiftShaver"
if [ -n "$NZ" ]; then cp "$NZ" "$P/ShapeShiftShaver-nozero"; strip "$P/ShapeShiftShaver-nozero"; fi
SDL=$(ldd "$BIN" | awk '/libSDL2-2.0.so.0/ {print $3}')
[ -n "$SDL" ] && cp -L "$SDL" "$P/lib/libSDL2-2.0.so.0"
cp "$HERE/shapeshiftshaver.png" "$REPO/BasiliskII/src/SDL/keycodes" "$REPO/BasiliskII/src/SDL/startup_default.wav" "$P/"
sed "s/@VERSION@/$V/g" "$HERE/README.txt" > "$P/README.txt"
tar czf "$T/payload.tgz" -C "$P" .
RUN="$OUT/ShapeShiftShaver-$V-linux-x86_64.run"
sed "s/@VERSION@/$V/g" "$HERE/header.sh" | cat - "$T/payload.tgz" > "$RUN"
chmod +x "$RUN"; rm -rf "$T"; echo "$RUN"
