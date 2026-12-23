#!/bin/bash
# timercheck.sh [COMMIT|""] [SECONDS] [WINDOW us] [TASKS]: the Mac's Time
# Manager thread under Linux (see timercheck.cpp), with the tree's timer.cpp or
# a commit's. r78 (4aae4e41), window 2, one task: it stops for good. r79: 0.
# OS=LINUX timercheck.sh ...: the Linux one.
set -eu
cd "$(dirname "$0")/../../.."
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
if [ -n "${1:-}" ]; then git show "$1:BasiliskII/src/timer.cpp"; else cat BasiliskII/src/timer.cpp; fi |
	grep -v '^#include' > "$D/timer_under_test.cpp"
grep -q wakeup_time_cond "$D/timer_under_test.cpp" && H=-DHAS_COND || H=
g++ -O2 -w ${OS:+-D$OS} $H -I"$D" -o "$D/t" tools/lab/timercheck/timercheck.cpp -lpthread
"$D/t" "${2:-10}" "${3:-2}" "${4:-1}"
