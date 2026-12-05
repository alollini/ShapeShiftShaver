#!/bin/sh
# slirp <-> Mac OS packet queues (0.1.17): old pipe way vs pkt_ring.
# No sudo. Usage: tools/ethertest/run.sh   (from the repository)
set -e
d=$(mktemp -d)
c++ -O2 -Wall -pthread -o "$d/ring_test" "$(dirname "$0")/ring_test.cpp"
"$d/ring_test"
r=$?
rm -rf "$d"
exit $r
