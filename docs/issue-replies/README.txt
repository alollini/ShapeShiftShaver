Answers to GitHub issues, posted with a release (0.1.51)

docs/issue-replies/vX.Y.Z/N.md is posted as a comment on issue N of this
repository when release vX.Y.Z is published (release job of
.github/workflows/build.yml, tools/ci/post_replies.sh). Each comment ends with
a hidden marker, so publishing again never posts the same answer twice.

Why: the Claude session's GitHub access can push code but cannot write issue
comments; Alex asked (12 Dec 2026) that Claude answer testers itself, at the
moment the version that fixes their issue is out. The comments appear as
github-actions[bot]; each answer is signed and says it was posted with the
release.

Write: plain GitHub Markdown, English, no @mentions (the issue's author is
notified anyway), the exact tests to make on that version, and what to attach
(the profile from the UNIX folder).
