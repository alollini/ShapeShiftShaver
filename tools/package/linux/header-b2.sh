#!/bin/sh
# Basilisk II (SSS @VERSION@) for Linux @ARCH@ (@FOR@). Self-installing, no sudo.
#   sh BasiliskII-SSS-@VERSION@-linux-@ARCH@.run              install or update
#   sh BasiliskII-SSS-@VERSION@-linux-@ARCH@.run --uninstall  remove it
# Puts the program in ~/.local/share/BasiliskII-SSS, a launcher in
# ~/.local/bin, a menu entry and a desktop icon.
set -e
APP="$HOME/.local/share/BasiliskII-SSS"
BIN="$HOME/.local/bin/BasiliskII"
MENU="$HOME/.local/share/applications/basiliskii-sss.desktop"
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
[ -n "$DESK" ] && [ -d "$DESK" ] || DESK="$HOME/Desktop"

if [ "$1" = "--uninstall" ]; then
	rm -rf "$APP"; rm -f "$BIN" "$MENU" "$DESK/BasiliskII.desktop"
	echo "Basilisk II removed (its settings file kept)."
	exit 0
fi
if [ ! -e @LOADER@ ]; then
	echo "This installer is for 64-bit Linux on @ARCH@; this computer runs $(uname -m) in $(getconf LONG_BIT)-bit mode."
	echo "Take the other download (x86_64: Intel and AMD; arm64: Raspberry Pi with a 64-bit system)."
	exit 1
fi

mkdir -p "$APP" "$HOME/.local/bin" "$HOME/.local/share/applications" "$DESK"
# the program travels as a tar.gz after the __PAYLOAD__ line of this file
N=$(LC_ALL=C awk '/^__PAYLOAD__$/ { print NR + 1; exit }' "$0")
LC_ALL=C tail -n +"$N" "$0" | tar -xz -C "$APP"

# launcher: bundled SDL2 first, then the program
cat > "$BIN" <<EOF2
#!/bin/sh
export LD_LIBRARY_PATH="$APP/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
exec "$APP/BasiliskII" "\$@"
EOF2
chmod +x "$BIN" "$APP/BasiliskII"

cat > "$MENU" <<EOF2
[Desktop Entry]
Type=Application
Name=Basilisk II
GenericName=68k Macintosh emulator
Comment=System 7 to Mac OS 8.1 on an emulated 68k Macintosh
Exec=$BIN
Icon=$APP/basiliskii.png
Terminal=false
Categories=System;Emulator;
EOF2
cp -f "$MENU" "$DESK/BasiliskII.desktop"
chmod +x "$MENU" "$DESK/BasiliskII.desktop"
# refresh the menu (Trinity, KDE, others); harmless if absent
for t in kbuildsycoca tdebuildsycoca; do command -v $t >/dev/null 2>&1 && $t >/dev/null 2>&1 || true; done
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true

echo "Basilisk II (SSS @VERSION@) installed: menu entry (System: Basilisk II), desktop icon ($DESK), launcher $BIN"
echo "Settings: their window opens at the first launch; later, Ctrl + comma while Mac OS runs"
echo "How to start: $APP/README.txt"
# things that need sudo are only reported here, never done
[ -e /usr/lib/@TRIPLET@/libgtk-3.so.0 ] || echo "Basilisk II needs GTK3 (its message boxes):  sudo apt install libgtk-3-0t64"
exit 0
__PAYLOAD__
