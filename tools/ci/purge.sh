#!/bin/bash
# Purge of the old Actions runs and their downloads (ORCHESTRE 003, 17 Dec).
# Kept: the runs of the commits of the releases still online, the runs of the
# heads of main and ci (the next release is built from them: its publish step
# takes the Linux and Probe downloads of the "ci" run of the same commit), and
# any run not finished.
# r72: the heads were not kept, and a purge on 21 Dec deleted the "ci" run
# while the publication of r72 needed its downloads: that publication failed
# ("Downloads built by an earlier run of this commit": not found).
# Run from the Mac mini M4 (gh logged in):  bash tools/ci/purge.sh        = list only
#                                           bash tools/ci/purge.sh go     = delete
R=alollini/ShapeShiftShaver
# r72: never while a run is in progress. A publication takes builds from
# earlier runs of its commit, some chosen when it starts: on 21 Dec a second
# publication failed when the run it had chosen was deleted under it.
busy=$(gh api "repos/$R/actions/runs?per_page=100" --jq '[.workflow_runs[] | select(.status != "completed")] | length' 2>/dev/null)
if [ -z "$busy" ]; then echo "no answer from GitHub: nothing deleted"; exit 1; fi
if [ "$busy" != 0 ]; then
  echo "$busy run(s) in progress: nothing is deleted while one runs. Again when it has ended."
  exit 1
fi
keep=$( { gh api "repos/$R/releases" --jq '.[].tag_name' 2>/dev/null \
            | while read t; do gh api "repos/$R/commits/$t" --jq .sha; done
          for b in main ci; do gh api "repos/$R/commits/$b" --jq .sha 2>/dev/null; done; } | sort -u)
echo "kept commits: $keep"
n=0
for id in $(gh api "repos/$R/actions/runs" --paginate \
              --jq '.workflow_runs[] | select(.status == "completed") | [.id,.head_sha] | @tsv' | \
            awk -v k="$keep" 'index(k,$2)==0 {print $1}'); do
  n=$((n+1)); [ "$1" = go ] && gh api -X DELETE "repos/$R/actions/runs/$id" --silent
done
echo "runs to delete (their downloads go with them): $n"
[ "$1" = go ] || echo "nothing deleted: add 'go'"
