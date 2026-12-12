#!/bin/bash
# post_replies.sh TAG: answers prepared for a release, posted when it is
# published (0.1.51). docs/issue-replies/TAG/N.md is posted as a comment on
# issue N of this repository, once: each comment ends with a hidden marker,
# and an issue that already has it is skipped (a publish run done again).
# Why: the Claude session's GitHub access cannot write issue comments (403),
# Alex asked that Claude answer testers itself; the workflow's own token can.
# Needs GH_TOKEN with issues: write. A failed answer warns, never fails the run.
set -uo pipefail
TAG=$1
D=docs/issue-replies/$TAG
[ -d "$D" ] || { echo "no answers prepared for $TAG"; exit 0; }
for f in "$D"/*.md; do
	[ -f "$f" ] || continue
	n=$(basename "$f" .md)
	[[ $n =~ ^[0-9]+$ ]] || { echo "skipped $f (name must be the issue number)"; continue; }
	mark="<!-- sss-reply $TAG #$n -->"
	if ! bodies=$(gh api "repos/$GITHUB_REPOSITORY/issues/$n/comments" --paginate --jq '.[].body'); then
		echo "::warning::issue $n: could not read its comments, not answered"
		continue
	fi
	if printf '%s\n' "$bodies" | grep -F -- "$mark" > /dev/null; then
		echo "issue $n: already answered for $TAG"
		continue
	fi
	{ cat "$f"; printf '\n%s\n' "$mark"; } > /tmp/sss-reply.md
	if gh issue comment "$n" --repo "$GITHUB_REPOSITORY" --body-file /tmp/sss-reply.md; then
		echo "issue $n: answered"
	else
		echo "::warning::issue $n: the answer could not be posted"
	fi
done
exit 0
