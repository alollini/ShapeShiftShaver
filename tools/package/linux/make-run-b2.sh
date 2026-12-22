#!/bin/sh
# make-run-b2.sh VERSION BINARY OUTDIR - build the Linux self-installer of
# Basilisk II, BasiliskII-SSS-VERSION-linux-x86_64.run (r75; no sudo to
# install; bundles SDL2 and the keycodes file, as ShapeShiftShaver's).
set -e
V=$1; BIN=$2; OUT=${3:-.}
HERE=$(cd "$(dirname "$0")" && pwd); REPO=$HERE/../../..
T=$(mktemp -d); P=$T/payload; mkdir -p "$P/lib"
cp "$BIN" "$P/BasiliskII"; strip "$P/BasiliskII"
SDL=$(ldd "$BIN" | awk '/libSDL2-2.0.so.0/ {print $3}')
[ -n "$SDL" ] && cp -L "$SDL" "$P/lib/libSDL2-2.0.so.0"
cp "$REPO/BasiliskII/src/SDL/keycodes" "$REPO/BasiliskII/src/SDL/startup_default.wav" "$P/"
cp "$REPO/BasiliskII/dist/freedesktop/io.github.kanjitalk755.macemu.basilisk.png" "$P/basiliskii.png"
{ sed "s/@VERSION@/$V/g" "$REPO/tools/package/basilisk2/README.txt"
  printf '%s\n' "" "Linux x86_64, installed by BasiliskII-SSS-$V-linux-x86_64.run (no sudo)." \
    "Program:   ~/.local/share/BasiliskII-SSS/BasiliskII (+ SDL2 in lib/)" \
    "Launcher:  ~/.local/bin/BasiliskII" \
    "Settings:  ~/.config/BasiliskII/prefs (or ~/.basilisk_ii_prefs if you have one)"; } > "$P/README.txt"
tar czf "$T/payload.tgz" -C "$P" .
RUN="$OUT/BasiliskII-SSS-$V-linux-x86_64.run"
sed "s/@VERSION@/$V/g" "$HERE/header-b2.sh" | cat - "$T/payload.tgz" > "$RUN"
chmod +x "$RUN"; rm -rf "$T"; echo "$RUN"
