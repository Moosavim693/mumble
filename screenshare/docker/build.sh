#!/usr/bin/env bash
# Build the portable Linux bundle (AppImage + tar.gz) inside an Ubuntu 24.04 container,
# so your own system's packages don't matter. Output goes to ./dist in the repo.
#
#   git clone --recursive -b screenshare https://github.com/Moosavim693/mumble.git
#   cd mumble && ./screenshare/docker/build.sh
#
# QtWebEngine: uses the CI-built one (with PipeWire) when it's published, else builds
# it locally. That takes hours, ~40 GB of disk and ~2 GB RAM per job; it resumes if you
# re-run after stopping it. Force a local build with BUILD_QTWEBENGINE=1.
#
# Env: CACHE_DIR (default ~/.cache/mumble-share-build), JOBS, BUILD_QTWEBENGINE=1.
# Works with docker or podman.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CACHE="${CACHE_DIR:-$HOME/.cache/mumble-share-build}"
ENGINE="${ENGINE:-$(command -v docker || command -v podman || true)}"
[ -n "$ENGINE" ] || { echo "Install docker or podman first." >&2; exit 1; }

if [ ! -f "$ROOT/3rdparty/cmake-compiler-flags/CompilerFlags.cmake" ] || [ ! -f "$ROOT/3rdparty/speexdsp/include/speex/speex_preprocess.h" ]; then
	echo "Submodules are missing. Run: git submodule update --init --recursive" >&2
	exit 1
fi

mkdir -p "$CACHE"
"$ENGINE" build -t mumble-share-builder "$ROOT/screenshare/docker"

user_args=(--user "$(id -u):$(id -g)")
[[ "$(basename "$ENGINE")" == podman ]] && user_args=(--userns=keep-id)

tty_args=()
[ -t 1 ] && tty_args=(-it)

"$ENGINE" run --rm "${tty_args[@]}" "${user_args[@]}" \
	-e HOME=/tmp -e JOBS="${JOBS:-}" -e BUILD_QTWEBENGINE="${BUILD_QTWEBENGINE:-0}" -e VERSION="${VERSION:-}" \
	-v "$ROOT:/src:z" -v "$CACHE:/cache:z" -w /src \
	mumble-share-builder screenshare/docker/inside.sh

echo
echo "Done:"
ls -la "$ROOT/dist"
