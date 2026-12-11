#!/usr/bin/env bash
# Build the screen-share fork of Mumble plus share-helper against the system Qt 6
# (Arch / Omarchy). The system qt6-webengine has PipeWire support, which Wayland
# screen capture needs; the Qt from qt.io does not.
#
#   git clone --recursive -b screenshare https://github.com/Moosavim693/mumble.git
#   cd mumble && ./screenshare/build-linux.sh
#
# Result: ~/.local/opt/mumble-share/{mumble,share-helper} and a "Mumble (screen share)"
# launcher. Re-run after `git pull && git submodule update --init --recursive`.
#
# Env: PREFIX (install dir), JOBS (parallel jobs), SKIP_DEPS=1 (don't call pacman).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PREFIX="${PREFIX:-$HOME/.local/opt/mumble-share}"
JOBS="${JOBS:-$(nproc)}"

if [ ! -f "$ROOT/3rdparty/cmake-compiler-flags/CompilerFlags.cmake" ] || [ ! -f "$ROOT/3rdparty/speexdsp/include/speex/speex_preprocess.h" ]; then
	echo "Submodules are missing. Run: git submodule update --init --recursive" >&2
	exit 1
fi

if [[ "${SKIP_DEPS:-0}" != 1 ]] && command -v pacman >/dev/null; then
	sudo pacman -S --needed \
		base-devel cmake ninja git python \
		qt6-base qt6-svg qt6-tools qt6-webengine qt6-webchannel \
		protobuf openssl poco boost opus libsndfile alsa-lib libpulse libx11 libxi mesa
fi

echo "==> share-helper"
cmake -S "$ROOT/screenshare/share-helper" -B "$ROOT/build-share-helper" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release
cmake --build "$ROOT/build-share-helper" -j "$JOBS"

echo "==> mumble client"
cmake -S "$ROOT" -B "$ROOT/build-client" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-Dclient=ON -Dserver=OFF \
	-Dtests=OFF -Dplugins=OFF -Doverlay=OFF -Doverlay-xcompile=OFF \
	-Dupdate=OFF -Dtranslations=OFF -Dzeroconf=OFF -Dspeechd=OFF \
	-Dwarnings-as-errors=OFF \
	-DBUILD_NUMBER=0
cmake --build "$ROOT/build-client" -j "$JOBS" --target mumble

echo "==> install to $PREFIX"
mkdir -p "$PREFIX"
install -m 755 "$ROOT/build-client/mumble" "$PREFIX/mumble"
install -m 755 "$ROOT/build-share-helper/share-helper" "$PREFIX/share-helper"

apps="$HOME/.local/share/applications"
mkdir -p "$apps"
cat > "$apps/mumble-share.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Mumble (screen share)
Comment=Mumble with screen sharing
Exec=$PREFIX/mumble %U
Icon=mumble
Terminal=false
Categories=Network;Chat;
MimeType=x-scheme-handler/mumble;
EOF

echo
echo "Done. Start it from your launcher (\"Mumble (screen share)\") or run:"
echo "  $PREFIX/mumble"
