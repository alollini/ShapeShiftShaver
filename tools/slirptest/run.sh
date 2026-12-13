#!/bin/sh
# slirp: a dead host connection reaches Mac OS as a reset (0.1.20).
#   reset: the server resets the connection -> the guest gets RST (old: FIN)
#   drop:  the server vanishes (firewall rule; root + iptables only)
#          -> the guest gets RST after about 30 s here (built with a 30 s
#          timeout to run faster; ShapeShiftShaver uses 120 s; old: ~15 min)
#   refused: no server -> the guest gets RST
#   slow: the server answers after ~3 s -> the guest gets connected (0.1.39;
#         old: slirp reset it after 0.75 s; Linux: the full-queue trick)
#   retry: the server answers after ~21 s -> slirp tries afresh every 10 s
#         and the guest gets connected (0.1.40)
# Each also checks slirp's network events for the profiles (0.1.22).
#   ping: a guest ping gets a real answer through an ICMP socket (0.1.38)
#   redir: a redirected port (Mac OS File Sharing) takes connections from the
#          local network only (0.1.54); root: 192.0.2.77 put on lo for the
#          "outside" source when the machine has no such address
# No sudo needed for "reset", "ping" and "redir".
#   frag: guest input checks (0.1.56): DHCP still answered, a fragmented
#         UDP datagram reassembled whole (in order and reversed), malformed
#         UDP and TCP options handled; with AddressSanitizer where available
# Usage: tools/slirptest/run.sh [ping|redir|frag]
# (from the repository; "ping", "redir" or "frag" runs that test only, e.g. on macOS)
set -e
here=$(cd "$(dirname "$0")" && pwd)
src="$here/../../BasiliskII/src/slirp"
d=$(mktemp -d)
cat > "$d/config.h" <<'H'
#define HAVE_INET_ATON 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRDUP 1
#define HAVE_STRERROR 1
#define HAVE_SYS_IOCTL_H 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_WAIT_H 1
#define HAVE_UNISTD_H 1
#define HAVE_MEMMOVE 1
#define HAVE_READV 1
#define SIZEOF_INT 4
#define SIZEOF_SHORT 2
#define SIZEOF_VOID_P __SIZEOF_POINTER__
H
: > "$d/version.h"
for f in "$src"/*.c; do
	cc -O1 -w -DHAVE_CONFIG_H -DSSS_LINK_TIMEOUT=30 -I"$d" -I"$src" -c "$f" -o "$d/$(basename "$f" .c).o"
done
cc -O1 -w -o "$d/dead_link" "$here/dead_link.c" "$d"/*.o
cc -O1 -w -o "$d/ping" "$here/ping.c" "$d"/*.o
cc -O1 -w -o "$d/redir" "$here/redir.c" "$d"/*.o
r=0
if [ "$1" != redir ] && [ "$1" != ping ]; then
	# 0.1.56: guest input checks, under AddressSanitizer when the compiler has it
	asan=-fsanitize=address
	echo 'int main(void){return 0;}' > "$d/t.c"
	cc $asan -o "$d/t" "$d/t.c" 2>/dev/null || asan=
	mkdir "$d/a"
	for f in "$src"/*.c; do
		cc -O1 -g -w $asan -DHAVE_CONFIG_H -DSSS_LINK_TIMEOUT=30 -I"$d" -I"$src" -c "$f" -o "$d/a/$(basename "$f" .c).o"
	done
	cc -O1 -g -w $asan -o "$d/frag" "$here/frag.c" "$d"/a/*.o
	echo "guest input (0.1.56)${asan:+, AddressSanitizer}:"
	"$d/frag" || r=1
fi
if [ "$1" = frag ]; then rm -rf "$d"; exit $r; fi
if [ "$1" != redir ]; then
	echo "ping (0.1.38):"
	"$d/ping" || r=1
fi
if [ "$1" = ping ]; then rm -rf "$d"; exit $r; fi
echo "redir (0.1.54):"
added=
if [ "$(id -u)" = 0 ] && command -v ip >/dev/null 2>&1 && ! ip -4 addr show lo | grep 192.0.2.77 >/dev/null; then
	ip addr add 192.0.2.77/32 dev lo && added=1
fi
"$d/redir" || r=1
[ -n "$added" ] && ip addr del 192.0.2.77/32 dev lo
if [ "$1" = redir ]; then rm -rf "$d"; exit $r; fi
"$d/dead_link" reset || r=1
"$d/dead_link" refused || r=1
if [ "$(uname)" = Linux ]; then
	"$d/dead_link" slow || r=1
	"$d/dead_link" retry || r=1
fi
if [ "$(id -u)" = 0 ] && command -v iptables >/dev/null 2>&1; then
	"$d/dead_link" drop || r=1
else
	echo "drop test skipped (needs root and iptables)"
fi
rm -rf "$d"
exit $r
