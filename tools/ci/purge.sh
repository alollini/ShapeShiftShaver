#!/bin/bash
# One-off purge (ORCHESTRE 003, 17 Dec): deletes the old Actions runs and
# downloads, keeps the runs of the commits of the releases still online.
# Run from the Mac mini M4 (gh logged in):  bash tools/ci/purge.sh        = list only
#                                           bash tools/ci/purge.sh go     = delete
R=alollini/ShapeShiftShaver
keep=$(gh api "repos/$R/releases" --jq '.[].tag_name' 2>/dev/null \
       | while read t; do gh api "repos/$R/commits/$t" --jq .sha; done)
echo "kept commits: $keep"
n=0
for id in $(gh api "repos/$R/actions/runs" --paginate --jq '.workflow_runs[] | [.id,.head_sha] | @tsv' | \
            awk -v k="$keep" 'index(k,$2)==0 {print $1}'); do
  n=$((n+1)); [ "$1" = go ] && gh api -X DELETE "repos/$R/actions/runs/$id" --silent
done
echo "runs to delete (their downloads go with them): $n"
[ "$1" = go ] || echo "nothing deleted: add 'go'"
