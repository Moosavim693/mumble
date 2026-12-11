#!/usr/bin/env bash
# Build Qt WebEngine with PipeWire screen capture into an existing Qt install.
#   QT_ROOT_DIR=/path/to/Qt/6.9.3/gcc_64 WORK=/big/disk ./screenshare/build-qtwebengine.sh
# Resumable: re-running continues the build (and ccache keeps finished objects).
# Needs ~40 GB in WORK and about 2 GB of RAM per parallel job.
set -euo pipefail

PATCHES="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/qtwebengine"
: "${QT_ROOT_DIR:?set QT_ROOT_DIR to the Qt install, e.g. .../6.9.3/gcc_64}"
: "${WORK:?set WORK to a directory with ~40 GB free}"
QT_VERSION="${QT_VERSION:-6.9.3}"
SRC="$WORK/qtwebengine-everywhere-src-$QT_VERSION"
BUILD="$WORK/qtwebengine-build"
export CCACHE_DIR="${CCACHE_DIR:-$WORK/ccache}"
export CCACHE_MAXSIZE="${CCACHE_MAXSIZE:-12G}"

if [ -z "${JOBS:-}" ]; then
	mem_gb=$(awk '/MemTotal/ {print int($2 / 1048576)}' /proc/meminfo)
	JOBS=$(( mem_gb / 2 ))
	[ "$JOBS" -gt "$(nproc)" ] && JOBS=$(nproc)
	[ "$JOBS" -lt 1 ] && JOBS=1
fi
echo "QtWebEngine $QT_VERSION -> $QT_ROOT_DIR, $JOBS jobs"

mkdir -p "$WORK"
if [ ! -d "$SRC" ]; then
	curl -fL -o "$WORK/qtwebengine.tar.xz" \
		"https://download.qt.io/archive/qt/${QT_VERSION%.*}/$QT_VERSION/submodules/qtwebengine-everywhere-src-$QT_VERSION.tar.xz"
	tar -C "$WORK" -xf "$WORK/qtwebengine.tar.xz" && rm "$WORK/qtwebengine.tar.xz"
	for p in "$PATCHES"/*.patch; do
		echo "applying $p"
		patch -d "$SRC" -p1 --forward < "$p"
	done
fi

if [ ! -f "$BUILD/build.ninja" ]; then
	mkdir -p "$BUILD" && cd "$BUILD"
	"$QT_ROOT_DIR/bin/qt-configure-module" "$SRC" -- \
		-G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
		-DFEATURE_webengine_webrtc=ON \
		-DFEATURE_webengine_webrtc_pipewire=ON \
		-DFEATURE_qtpdf_build=OFF \
		-DFEATURE_qtwebengine_quick_build=OFF \
		-DFEATURE_webengine_printing_and_pdf=OFF \
		-DFEATURE_webengine_spellchecker=OFF \
		-DFEATURE_webengine_pepper_plugins=OFF \
		-DFEATURE_webengine_kerberos=OFF \
		-DFEATURE_webenginedriver=OFF 2>&1 | tee configure.log
	if grep -q "QtWebEngine won't be built" configure.log; then
		rm -f build.ninja
		echo "QtWebEngine configure checks failed (see above)" >&2
		exit 1
	fi
fi

cd "$BUILD"
cmake --build . --parallel "$JOBS"
cmake --install .

lib="$QT_ROOT_DIR/lib/libQt6WebEngineCore.so.$QT_VERSION"
grep -q -a pw_stream_new "$lib" || { echo "QtWebEngine was built without PipeWire" >&2; exit 1; }
echo "QtWebEngine with PipeWire installed into $QT_ROOT_DIR"
