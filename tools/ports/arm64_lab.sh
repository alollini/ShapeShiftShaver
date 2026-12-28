#!/bin/bash
# arm64_lab.sh - the whole program of the Raspberry Pi 5, compiled and run on
# this PC by qemu-aarch64 (r86). To see it work, not to time it: a start of Mac OS
# 9.0.4 takes two minutes. Debian 13's arm64 packages are unpacked in WORK/root,
# nothing of theirs is installed nor run on its own.
#   arm64_lab.sh build TREE WORK [BasiliskII]   TREE: a COPY of the repository
#         (configure writes in it); makes WORK/ShapeShiftShaver or WORK/BasiliskII
#   arm64_lab.sh run WORK/PROGRAM [options]     DISPLAY, HOME: the caller's (tools/lab)
# Needs g++-aarch64-linux-gnu, qemu-user, autoconf, automake, 1 GB in WORK.
set -e
case "$1" in
run)
	P=$2; shift 2
	exec qemu-aarch64 -L "$(dirname "$P")/root" "$P" "$@";;
build) ;;
*) sed -n 2,9p "$0"; exit 2;;
esac
TREE=$(cd "$2" && pwd); mkdir -p "$3/deb" "$3/root" "$3/bin" "$3/lib" "$3/inc"; W=$(cd "$3" && pwd); R=$W/root
if [ ! -e "$W/lib/libSDL2.so" ]; then
	mkdir -p "$R/usr/lib"; [ -e "$R/lib" ] || ln -s usr/lib "$R/lib"
	python3 -I - "$W" libsdl2-2.0-0 libmpfr6 libstdc++6 libcurl4t64 libsdl2-dev- libmpfr-dev- libgmp-dev- <<'PY'
# The packages, with what they depend on ("-" at the end: that one only)
import lzma, os, re, subprocess, sys, urllib.request
B, W = 'http://deb.debian.org/debian/', sys.argv[1]
P = W + '/Packages'
if not os.path.exists(P):
    open(P, 'wb').write(lzma.decompress(urllib.request.urlopen(B + 'dists/trixie/main/binary-arm64/Packages.xz').read()))
db, provides = {}, {}
for block in open(P, encoding='utf-8').read().split('\n\n'):
    f = dict(re.findall(r'^([A-Za-z-]+): (.*)$', block, re.M))
    if 'Package' in f:
        db[f['Package']] = f
        for p in re.split(r',\s*', f.get('Provides', '')):
            provides.setdefault(p.split(' ')[0], f['Package'])
skip = 'debconf debconf-2.0 init-system-helpers perl perl-base adduser systemd dbus ucf python3 python3-minimal sensible-utils tzdata shared-mime-info hicolor-icon-theme'.split()
todo, have = sys.argv[2:], set()
while todo:
    p = todo.pop()
    alone, p = p.endswith('-'), p.rstrip('-')
    p = p if p in db else provides.get(p)
    if not p or p in have or p in skip:
        continue
    have.add(p)
    deb = W + '/deb/' + os.path.basename(db[p]['Filename'])
    if not os.path.exists(deb):
        open(deb, 'wb').write(urllib.request.urlopen(B + db[p]['Filename']).read())
    subprocess.run(['dpkg-deb', '-x', deb, W + '/root'], check=True)
    if not alone:
        for d in re.split(r',\s*', db[p].get('Depends', '') + ',' + db[p].get('Pre-Depends', '')):
            if d:
                todo.append(re.split(r'[ (:|]', d.strip())[0])
print(len(have), 'packages')
PY
	A=$R/usr/lib/aarch64-linux-gnu; mkdir -p "$W/inc/SDL2"
	for f in "$R"/usr/include/SDL2/*.h "$R"/usr/include/aarch64-linux-gnu/SDL2/*.h; do [ -L "$f" ] || cp "$f" "$W/inc/SDL2/"; done
	cp "$R/usr/include/mpfr.h" "$R/usr/include/aarch64-linux-gnu/gmp.h" "$W/inc/"
	ln -s "$A/libSDL2-2.0.so.0" "$W/lib/libSDL2.so"; ln -s "$A/libmpfr.so.6" "$W/lib/libmpfr.so"; ln -s "$A/libgmp.so.10" "$W/lib/libgmp.so"
	# pkg-config and sdl2-config that know SDL 2 only
	printf '#!/bin/sh\ncase "$*" in *sdl2*) ;; *version*) echo 1.8; exit 0;; *) exit 1;; esac\nexec "%s/bin/sdl2-config" "$@"\n' "$W" > "$W/bin/pkg-config"
	printf '#!/bin/sh\ncase "$*" in *--cflags*) echo "-D_REENTRANT -I%s/inc/SDL2 -I%s/inc";; *--libs*) echo "-L%s/lib -lSDL2";; *version*) echo 2.32.4;; esac\n' "$W" "$W" "$W" > "$W/bin/sdl2-config"
	chmod +x "$W/bin/pkg-config" "$W/bin/sdl2-config"
fi
B=${4:-SheepShaver}; P=$B; [ $B = SheepShaver ] && P=ShapeShiftShaver
cd "$TREE/$B/src/Unix"
export PATH=$W/bin:$PATH PKG_CONFIG=$W/bin/pkg-config SDL2_CONFIG=$W/bin/sdl2-config
export LDFLAGS="-L$W/lib -Wl,-rpath-link,$R/usr/lib/aarch64-linux-gnu -Wl,--allow-shlib-undefined"
if [ ! -f Makefile ]; then
	NO_CONFIGURE=1 ./autogen.sh > "$W/configure.log" 2>&1
	# its small test programs are run, by qemu
	sed -i -e 's/if test "\$cross_compiling" = yes/if test no = yes/' -e "s#\./conftest\(\.\?\$ac_\)#qemu-aarch64 -L $R ./conftest\1#" configure
	./configure --host=aarch64-linux-gnu --build=x86_64-linux-gnu cross_compiling=no --without-gtk \
		CC=aarch64-linux-gnu-gcc CXX=aarch64-linux-gnu-g++ CFLAGS=-O2 CXXFLAGS=-O2 \
		ac_cv_file__dev_ptc=no ac_cv_file__dev_ptmx=yes >> "$W/configure.log" 2>&1
fi
if [ $B = BasiliskII ] && [ ! -f cpuemu.cpp ]; then		# two programs that write the 68k core
	U=$(sed -n 's/^UAE_PATH *= *//p' Makefile)
	make obj/build68k > "$W/make.log" 2>&1; qemu-aarch64 -L "$R" obj/build68k < "$U/table68k" > cpudefs.cpp
	make obj/gencpu >> "$W/make.log" 2>&1; qemu-aarch64 -L "$R" obj/gencpu
fi
make -j"$(nproc)" > "$W/make.log" 2>&1 || { grep -m5 error "$W/make.log"; exit 1; }
cp $P "$W/"; ls -l "$W/$P"
