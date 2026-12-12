#!/usr/bin/env bash
# Publish a screen-share release from your machine.
#
#   screenshare/release.sh share-v0.1.0                 tag, let CI build everything, publish
#   screenshare/release.sh share-v0.1.0 --local-linux   same, but build the Linux AppImage +
#                                                        tar.gz here in Docker (CI still builds Windows)
#
# What it does:
#   1. Tags the current commit (if the tag isn't on GitHub yet) and pushes the tag.
#      That starts the "Screenshare build" workflow, which builds Windows (and Linux).
#   2. With --local-linux, builds the Linux bundle in Docker while CI works.
#   3. Waits for the CI run, downloads its release-files artifact.
#   4. Creates the GitHub release if needed and uploads everything with your own gh login,
#      so it works even when the workflow's token isn't allowed to publish.
#
# Needs: git, gh (signed in: gh auth login), and docker or podman for --local-linux.
# Env: REPO (default Moosavim693/mumble).
set -euo pipefail

die() { echo "error: $*" >&2; exit 1; }

TAG="${1:-}"
[[ "$TAG" == share-v* ]] || die "usage: $0 share-vX.Y.Z [--local-linux]"
shift
LOCAL_LINUX=0
for arg in "$@"; do
	case "$arg" in
		--local-linux) LOCAL_LINUX=1 ;;
		*) die "unknown option: $arg" ;;
	esac
done

REPO="${REPO:-Moosavim693/mumble}"
VER="${TAG#share-v}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/dist-release"
cd "$ROOT"

command -v gh >/dev/null || die "install the GitHub CLI (gh) first"
gh auth status >/dev/null 2>&1 || die "sign in first: gh auth login"

# 1. Tag
if git ls-remote --exit-code --tags origin "refs/tags/$TAG" >/dev/null 2>&1; then
	echo "==> $TAG is already on GitHub, using it"
else
	git fetch --quiet origin
	if [ -z "$(git branch -r --contains HEAD 2>/dev/null)" ]; then
		die "HEAD ($(git rev-parse --short HEAD)) isn't on GitHub yet. Push your commits first."
	fi
	[ -z "$(git status --porcelain --untracked-files=no)" ] || echo "warning: you have uncommitted changes; they won't be in the release"
	echo "==> Tagging $(git rev-parse --short HEAD) as $TAG"
	git tag -a "$TAG" -m "Mumble screen share $VER"
	git push origin "$TAG"
fi

# 2. Linux in Docker (optional), while CI builds Windows
if [ "$LOCAL_LINUX" = 1 ]; then
	echo "==> Building the Linux bundle locally"
	git -c advice.detachedHead=false checkout --quiet "$TAG"
	trap 'git checkout --quiet -' EXIT
	git submodule update --init --recursive
	VERSION="$VER" ./screenshare/docker/build.sh
fi

# 3. Wait for CI
echo "==> Waiting for the CI run for $TAG"
RUN=""
for _ in $(seq 1 60); do
	RUN="$(gh run list -R "$REPO" -w screenshare.yml -b "$TAG" -L 1 --json databaseId -q '.[0].databaseId' 2>/dev/null || true)"
	[ -n "$RUN" ] && break
	sleep 10
done
[ -n "$RUN" ] || die "no CI run showed up for $TAG. Is GitHub Actions enabled on $REPO?"
echo "    https://github.com/$REPO/actions/runs/$RUN"
gh run watch "$RUN" -R "$REPO" --interval 60 >/dev/null || echo "warning: the CI run had failures; publishing what it produced"

# 4. Collect
rm -rf "$OUT" && mkdir -p "$OUT"
gh run download "$RUN" -R "$REPO" -n release-files -D "$OUT" 2>/dev/null \
	|| echo "warning: the run has no release-files artifact (did the Windows build fail?)"
rm -f "$OUT/SHA256SUMS"
if [ "$LOCAL_LINUX" = 1 ]; then
	rm -f "$OUT"/*.AppImage "$OUT"/*-linux-x86_64.tar.gz
	cp "$ROOT/dist/Mumble_Screen_Share-$VER-x86_64.AppImage" "$ROOT/dist/mumble-share-$VER-linux-x86_64.tar.gz" "$OUT/"
fi
[ -n "$(ls -A "$OUT")" ] || die "nothing to publish"
(cd "$OUT" && sha256sum -- * > SHA256SUMS)
echo "==> Files"
ls -lh "$OUT"

# 5. Publish
NOTES="$(mktemp)"
sed "s/{VERSION}/$VER/g" "$ROOT/screenshare/release-notes.md" > "$NOTES"
if ! gh release view "$TAG" -R "$REPO" >/dev/null 2>&1; then
	gh release create "$TAG" -R "$REPO" --verify-tag --prerelease --title "Mumble screen share $VER" --notes-file "$NOTES"
fi
gh release upload "$TAG" "$OUT"/* -R "$REPO" --clobber
rm -f "$NOTES"

echo
echo "Published: https://github.com/$REPO/releases/tag/$TAG"
