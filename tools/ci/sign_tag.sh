#!/bin/bash
# sign_tag.sh TAG COMMIT: signed annotated tag (SSH signature, the repository
# secret SIGNING_KEY), pushed to origin; prints GitHub's verdict. For GitHub to
# show "Verified", the matching PUBLIC key must be on Alex's account as a
# Signing key (Settings > SSH and GPG keys) and the tagger email is his
# noreply address. Used by build.yml (publish) and sign-test.yml.
set -euo pipefail
TAG=$1 SHA=$2
EMAIL=12020669+alollini@users.noreply.github.com
[ -n "${SIGNING_KEY:-}" ] || { echo "secret SIGNING_KEY is empty or missing: tag $TAG not signed"; exit 1; }
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
printf '%s\n' "$SIGNING_KEY" > "$d/key"; chmod 600 "$d/key"
ssh-keygen -y -f "$d/key" > "$d/key.pub" || { echo "SIGNING_KEY is not a usable private key (passphrase?)"; exit 1; }
echo "$EMAIL $(cat "$d/key.pub")" > "$d/allowed"
git config user.name alollini
git config user.email "$EMAIL"
git config gpg.format ssh
git config gpg.ssh.program ssh-keygen
git config user.signingkey "$d/key"
git config gpg.ssh.allowedSignersFile "$d/allowed"
git tag -s -m "ShapeShiftShaver $TAG" "$TAG" "$SHA"
git tag -v "$TAG"						# checked here first
git push origin "refs/tags/$TAG"
if [ -n "${GITHUB_REPOSITORY:-}" ] && command -v gh > /dev/null; then
	obj=$(git rev-parse "refs/tags/$TAG")
	gh api "repos/$GITHUB_REPOSITORY/git/tags/$obj" --jq '"GitHub says: verified=\(.verification.verified) reason=\(.verification.reason)"' || true
	echo "public key to register as a Signing key on GitHub: $(cat "$d/key.pub")"
fi
