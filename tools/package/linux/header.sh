#!/bin/sh
# ShapeShiftShaver @VERSION@ for Linux x86_64 (Debian 13 / Q4OS). Self-installing, no sudo.
#   sh ShapeShiftShaver-@VERSION@-linux-x86_64.run              install or update
#   sh ShapeShiftShaver-@VERSION@-linux-x86_64.run --uninstall  remove it
# Puts the program in ~/.local/share/ShapeShiftShaver, a launcher in
# ~/.local/bin, a menu entry and a desktop icon. Never touches SheepShaver.
set -e
APP="$HOME/.local/share/ShapeShiftShaver"
BIN="$HOME/.local/bin/ShapeShiftShaver"
MENU="$HOME/.local/share/applications/shapeshiftshaver.desktop"
MENU2="$HOME/.local/share/applications/shapeshiftshaver-settings.desktop"	# opens the settings window
DESK="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
[ -n "$DESK" ] && [ -d "$DESK" ] || DESK="$HOME/Desktop"

if [ "$1" = "--uninstall" ]; then
	rm -rf "$APP"; rm -f "$BIN" "$MENU" "$MENU2" "$DESK/ShapeShiftShaver.desktop" "$DESK/ShapeShiftShaver-Settings.desktop"
	echo "ShapeShiftShaver removed (settings in ~/.config/ShapeShiftShaver kept)."
	exit 0
fi

mkdir -p "$APP" "$HOME/.local/bin" "$HOME/.local/share/applications" "$DESK"
# the program travels as a tar.gz after the __PAYLOAD__ line of this file
N=$(LC_ALL=C awk '/^__PAYLOAD__$/ { print NR + 1; exit }' "$0")
LC_ALL=C tail -n +"$N" "$0" | tar -xz -C "$APP"

# launcher: bundled SDL2 first, then the program
cat > "$BIN" <<EOF2
#!/bin/sh
export LD_LIBRARY_PATH="$APP/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}"
exec "$APP/ShapeShiftShaver" "\$@"
EOF2
chmod +x "$BIN" "$APP/ShapeShiftShaver"
[ -e "$APP/ShapeShiftShaver-nozero" ] && chmod +x "$APP/ShapeShiftShaver-nozero"

cat > "$MENU" <<EOF2
[Desktop Entry]
Type=Application
Name=ShapeShiftShaver
GenericName=Mac OS 9 emulator
Comment=Mac OS 9.0.4 on an emulated PowerPC G4
Exec=$BIN
Icon=$APP/shapeshiftshaver.png
Terminal=false
Categories=System;Emulator;
EOF2
cat > "$MENU2" <<EOF2
[Desktop Entry]
Type=Application
Name=ShapeShiftShaver Settings
Comment=Settings window (disks, ROM, screen, profiles), then start
Exec=$BIN --settings
Icon=$APP/shapeshiftshaver.png
Terminal=false
Categories=System;Emulator;
EOF2
cp -f "$MENU" "$DESK/ShapeShiftShaver.desktop"
cp -f "$MENU2" "$DESK/ShapeShiftShaver-Settings.desktop"	# Linux has no menu bar to find it in
chmod +x "$MENU" "$MENU2" "$DESK/ShapeShiftShaver.desktop" "$DESK/ShapeShiftShaver-Settings.desktop"
# refresh the menu (Trinity, KDE, others); harmless if absent
for t in kbuildsycoca tdebuildsycoca; do command -v $t >/dev/null 2>&1 && $t >/dev/null 2>&1 || true; done
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$HOME/.local/share/applications" >/dev/null 2>&1 || true

echo "ShapeShiftShaver @VERSION@ installed: menu entries (System: ShapeShiftShaver, ShapeShiftShaver Settings), desktop icons for both ($DESK), launcher $BIN"
# things that need sudo are only reported here, never done
[ -e /usr/lib/x86_64-linux-gnu/libgtk-3.so.0 ] || echo "ShapeShiftShaver needs GTK3 (its message boxes):  sudo apt install libgtk-3-0t64"
if [ "$(cat /proc/sys/vm/mmap_min_addr 2>/dev/null)" != "0" ]; then
	if [ -e "$APP/ShapeShiftShaver-nozero" ]; then
		echo "This computer refuses address 0 (Linux's default): ShapeShiftShaver starts its engine without it,"
		echo "a little slower. For the fastest one (needs your password, sudo; not on a server):"
	else
		echo "Mac OS needs address 0 (Linux refuses it by default). Needs your password (sudo):"
	fi
	echo "  until the next restart:  sudo sysctl -w vm.mmap_min_addr=0"
	echo "  or for good (next boot): echo vm.mmap_min_addr=0 | sudo tee /etc/sysctl.d/60-shapeshiftshaver.conf"
	echo "  (for good lowers this kernel protection for all programs: fine on a personal computer, not on a server)"
fi
exit 0
__PAYLOAD__
