#!/usr/bin/env bash
# Runs inside the builder container (see build.sh next to this file).
set -euo pipefail

QT_VERSION=6.9.3
QT_ROOT_DIR="/cache/qt/$QT_VERSION/gcc_64"
ASSET_URL="https://github.com/Moosavim693/mumble/releases/download/qt-$QT_VERSION-webengine-pipewire/qt-$QT_VERSION-webengine-pipewire-linux-x86_64.tar.zst"
export CCACHE_DIR=/cache/ccache

if [ ! -f "$QT_ROOT_DIR/lib/libQt6WebEngineCore.so.$QT_VERSION" ]; then
	if [ "${BUILD_QTWEBENGINE:-0}" != 1 ] && curl -fsIL -o /dev/null "$ASSET_URL"; then
		echo "==> Using the CI-built Qt + QtWebEngine (PipeWire)"
		rm -rf "/cache/qt/$QT_VERSION" && mkdir -p "/cache/qt/$QT_VERSION"
		curl -fL "$ASSET_URL" | tar -C "/cache/qt/$QT_VERSION" -I zstd -x
	else
		echo "==> Building QtWebEngine with PipeWire locally (hours; resumable, just re-run)"
		[ -x "$QT_ROOT_DIR/bin/qmake" ] || /opt/aqt/bin/aqt install-qt linux desktop "$QT_VERSION" linux_gcc_64 \
			-m qtwebchannel qtpositioning qtserialport -O /cache/qt
		QT_ROOT_DIR="$QT_ROOT_DIR" WORK=/cache/qtwebengine ./screenshare/build-qtwebengine.sh
	fi
fi

echo "==> Mumble + share-helper bundle"
QT_ROOT_DIR="$QT_ROOT_DIR" ./screenshare/package-linux.sh
