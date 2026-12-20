#!/bin/bash
# printhold.sh NAME [ENV...]: the crash at Shut Down (manual section 15, 20 Dec):
# a background print job to the absent LPR printer, "Hold Job", Shut Down.
# SSS_BIN = the engine to try (default: start.sh's). Lab disk copy only.
name=$1; shift
cd "$(dirname "$0")"
bash start.sh $name 400 "$@"
sleep 50; bash click.sh 654 252; sleep 4                       # the DragThing alias alert
bash click.sh 215 200; sleep 1; bash click.sh 53 10; sleep 1.5; bash click.sh 103 302; sleep 6   # File > Print Window...
bash drag.sh 377 82 377 99; sleep 2; bash click.sh 397 142; sleep 1   # panel Background Printing > Background
bash key.sh Return; sleep 40                                    # Print; alert -8885
bash click.sh 552 403; sleep 8                                  # Hold Job
bash click.sh 500 600; sleep 1; bash click.sh 168 10; sleep 1.5; bash click.sh 207 120; sleep 30   # Special > Shut Down
pgrep -x ShapeShiftShave > /dev/null && echo "STILL RUNNING (crashed or stuck)" || echo "ended (shut down)"
grep "Illegal instruction\|has crashed" /tmp/lab/$name.log | head -4
