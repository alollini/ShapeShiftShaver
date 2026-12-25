#!/bin/bash
# haiku.sh VERSION [OUTDIR] - ShapeShiftShaver and Basilisk II for 64-bit
# Haiku, one package (.hpkg) each: a double-click installs it, the program is
# then in the Deskbar's Applications menu (docs/ports.txt). Compiled in a
# temporary copy: the repo's folders stay as they are.
# Runs in Haiku's own cross-compiler image, with pkg-config added:
#   docker run --rm -v "$PWD:/src" ghcr.io/haiku/cross-compiler:x86_64-r1beta5 \
#     sh -c 'apt-get update && apt-get install -y pkg-config && /src/tools/ports/haiku.sh VERSION /src/out'
# SDL 2 is compiled from its own source and is inside each program: nothing
# else to install on Haiku. SDL2_TGZ=file: no download.
set -e
V=${1:?usage: haiku.sh VERSION [OUTDIR]}
OUT=$(mkdir -p "${2:-.}" && cd "${2:-.}" && pwd)
REPO=$(cd "$(dirname "$0")/../.." && pwd)
H=x86_64-unknown-haiku
SDL=2.32.10
export PATH=/tools/cross-tools-x86_64/bin:$PATH
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cd "$REPO"; cp -r BasiliskII SheepShaver "$T/"
run()		# what, command...: its messages only if it fails
{
	what=$1; shift
	"$@" > "$T/log" 2>&1 || { tail -30 "$T/log"; echo "$what: failed"; exit 1; }
}

[ -n "$SDL2_TGZ" ] || { SDL2_TGZ=$T/sdl.tgz; curl -fsSL --retry 5 --retry-delay 10 -o "$SDL2_TGZ" \
	https://github.com/libsdl-org/SDL/releases/download/release-$SDL/SDL2-$SDL.tar.gz; }
echo "5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  $SDL2_TGZ" | sha256sum -c --quiet
tar xzf "$SDL2_TGZ" -C "$T"
sdl2() { cd "$T/SDL2-$SDL" && ./configure --host=$H --prefix="$T/sdl" --disable-shared && make -j"$(nproc)" && make install; }
run SDL2 sdl2
export PKG_CONFIG_LIBDIR=$T/sdl/lib/pkgconfig

# What configure finds on Haiku by running small programs, which this
# computer cannot do (compared with a configure run on Haiku itself, 23 Dec)
export ac_cv_mmap_anon=yes ac_cv_mmap_anonymous=yes ac_cv_mprotect_works=yes \
	ac_cv_signal_need_reinstall=no ac_cv_sigaction_need_reinstall=no \
	ac_cv_have_mach_exceptions=no ac_cv_have_win32_exceptions=no \
	ac_cv_have_asm_extended_signals=no ac_cv_have_extended_signals=yes \
	ac_cv_have_skip_instruction=yes ac_cv_file__dev_ptmx=no ac_cv_file__dev_ptc=no
conf()		# folder
{
	cd "$T/$1"
	conf1() { NO_CONFIGURE=1 ./autogen.sh && ./configure --host=$H --with-gtk=no; }
	run "$1, configure" conf1
	grep -qE "(Enable|Use) JIT compiler \.+ ?: yes" "$T/log" || { tail -30 "$T/log"; echo "$1: no JIT"; exit 1; }
}
conf SheepShaver/src/Unix
run ShapeShiftShaver make -j"$(nproc)"
conf BasiliskII/src/Unix
# Three small programs write the 68k processor's source: made and run here,
# by this computer's compiler, then left as they are (-o)
G="obj/build68k obj/gencpu obj/gencomp"
mkdir -p obj
run "68k source" make CC=gcc CXX=g++ $G cpuemu.cpp compemu.cpp
rm obj/*.o
run "Basilisk II" make -j"$(nproc)" $(printf -- '-o %s ' $G)

# Haiku's "package" looks for the licence texts where the image was made
mkdir -p /tmp/haiku/data && ln -sfn /system /tmp/haiku/data/system
# ... and, on Linux, for the files' BeOS attributes in this folder
attr()		# file, name, type, value
{
	D=/tools/attributes/$(stat -c %i "$1"); mkdir -p "$D"; N2=$(echo "$2" | sed 's/_/__/g')
	printf "$4" > "$D/_$N2"; echo "$3" | rev > "$D/t_$N2"
}
pack()		# program, its folder, package name, menu name, summary, read-me on standard input
{
	P=$T/$3; A=$P/apps/$4; N=${V#r}; N=$(echo "${N#v}" | tr -c 'A-Za-z0-9.\n' _)-1
	mkdir -p "$A" "$P/data/deskbar/menu/Applications"
	cp "$2/$1" "$A/"; $H-strip "$A/$1"
	# its own name in the Deskbar (without: SDL's, the same for both programs);
	# more than one copy may run (the disks have their own locks)
	attr "$A/$1" BEOS:TYPE MIMS 'application/x-vnd.Be-elfexecutable\0'
	attr "$A/$1" BEOS:APP_SIG MIMS "application/x-vnd.alollini-$1\\0"
	attr "$A/$1" BEOS:APP_FLAGS APPF '\1\0\0\0'
	cp "$REPO/BasiliskII/src/SDL/keycodes" "$REPO/BasiliskII/src/SDL/startup_default.wav" "$A/"
	cat > "$A/README.txt"
	ln -s "../../../../apps/$4/$1" "$P/data/deskbar/menu/Applications/$4"
	cat > "$P/.PackageInfo" <<-I
	name $3
	version $N
	architecture x86_64
	summary "$5"
	description "$5
	Read-me: /boot/system/apps/$4/README.txt"
	packager "alollini <https://github.com/alollini/ShapeShiftShaver>"
	vendor "alollini"
	licenses { "GNU GPL v2" }
	copyrights { "1997-2008 Christian Bauer, Marc Hellwig, Gwenole Beauchesne"
		"kanjitalk755, carbjo and contributors" "2026 alollini" }
	provides { $3 = $N }
	requires { haiku >= r1~beta5
		lib:libGL }
	urls { "https://github.com/alollini/ShapeShiftShaver" }
	I
	F=$OUT/$4-$V-haiku-x86_64.hpkg; rm -f "$F"
	run "$4, package" package create -q -C "$P" "$F"
	echo "$F"
}
HAIKU="64-bit Haiku (R1/beta5 or later): double-click the .hpkg to install it.
Start: Deskbar menu, Applications. Remove: HaikuDepot, or drag the .hpkg out
of /boot/system/packages (or /boot/home/config/packages)."
pack ShapeShiftShaver "$T/SheepShaver/src/Unix" shapeshiftshaver ShapeShiftShaver \
	"Mac OS 9.0.4 on this computer (PowerPC Macintosh emulator)" <<E2
ShapeShiftShaver $V - Mac OS 9.0.4 with the accuracy of a real PowerPC G4

$HAIKU

You need a Mac OS ROM file and a Mac OS 8.5 to 9.0.4 disk image: the settings
window, open at the first start, asks for them; then Start.
How to use it, best settings: https://github.com/alollini/ShapeShiftShaver
Settings: /boot/home/config/settings/ShapeShiftShaver
ShapeShiftShaver comes from SheepShaver; GNU General Public License v2.
E2
{ sed "s/@VERSION@/$V/g" "$REPO/tools/package/basilisk2/README.txt"
  printf '\n%s\nSettings: /boot/home/config/settings/BasiliskII\n' "$HAIKU"; } |
pack BasiliskII "$T/BasiliskII/src/Unix" basiliskii_sss BasiliskII-SSS \
	"System 7 to Mac OS 8.1 on this computer (68k Macintosh emulator)"
