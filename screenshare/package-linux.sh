#!/usr/bin/env bash
# Build the Mumble fork + share-helper against a Qt whose QtWebEngine has PipeWire
# (see .github/workflows/qtwebengine.yml) and package both as:
#   dist/Mumble_Screen_Share-<version>-x86_64.AppImage
#   dist/mumble-share-<version>-linux-x86_64.tar.gz   (portable folder, no FUSE needed)
#
# Everything except the base system (glibc, GL drivers, PipeWire/Pulse/ALSA clients)
# is bundled, protobuf and Qt included. CI runs this on Ubuntu 24.04, so the result
# needs glibc 2.39+: Ubuntu 24.04+, Debian 13+, Fedora 40+, Mint 22+, Arch, openSUSE TW.
#
#   QT_ROOT_DIR=/opt/qt/gcc_64 ./screenshare/package-linux.sh
#
# Note: deletes Qt SQL driver plugins Mumble doesn't use (psql, mysql, odbc, ...) from
# QT_ROOT_DIR, because linuxdeploy fails on their missing client libraries. Use a
# throwaway Qt copy, as CI does.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
: "${QT_ROOT_DIR:?set QT_ROOT_DIR to the Qt install, e.g. /opt/qt/gcc_64}"
OUT="${OUT:-$ROOT/dist}"
VERSION="${VERSION:-$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo dev)}"
JOBS="${JOBS:-$(nproc)}"
WORK="$ROOT/build-linux-bundle"
APPDIR="$WORK/AppDir"
NAME="mumble-share"

export PATH="$QT_ROOT_DIR/bin:$PATH"
mkdir -p "$OUT" "$WORK"

# Keep only the SQLite driver (all Mumble uses). linuxdeploy fails on the other
# drivers' missing client libraries (libmysqlclient, libpq, ...). Remove each plugin
# together with its CMake package, or find_package(Qt6 Sql) breaks on the next run.
for f in "$QT_ROOT_DIR"/plugins/sqldrivers/*.so; do
	[ -e "$f" ] || continue
	case "$(basename "$f")" in libqsqlite.so) ;; *) rm -f "$f" ;; esac
done
for f in "$QT_ROOT_DIR"/lib/cmake/Qt6Sql/Qt6Q*DriverPlugin*.cmake; do
	[ -e "$f" ] || continue
	case "$(basename "$f")" in Qt6QSQLiteDriverPlugin*) ;; *) rm -f "$f" ;; esac
done

echo "==> share-helper"
cmake -S "$ROOT/screenshare/share-helper" -B "$WORK/share-helper" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR"
cmake --build "$WORK/share-helper" -j "$JOBS"

echo "==> mumble client"
cmake -S "$ROOT" -B "$WORK/client" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
	-Dclient=ON -Dserver=OFF \
	-Dtests=OFF -Dplugins=OFF -Doverlay=OFF -Doverlay-xcompile=OFF \
	-Dupdate=OFF -Dtranslations=OFF -Dzeroconf=OFF -Dspeechd=OFF \
	-Dwarnings-as-errors=OFF -DBUILD_NUMBER=0
cmake --build "$WORK/client" -j "$JOBS" --target mumble

echo "==> AppDir"
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/bin"
install -m 755 "$WORK/client/mumble" "$APPDIR/usr/bin/mumble"
install -m 755 "$WORK/share-helper/share-helper" "$APPDIR/usr/bin/share-helper"

cat > "$WORK/$NAME.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Mumble (screen share)
Comment=Mumble voice chat with screen sharing
Exec=mumble %U
Icon=mumble-share
Terminal=false
Categories=Network;Chat;
MimeType=x-scheme-handler/mumble;
EOF
cp "$ROOT/icons/mumble.svg" "$WORK/$NAME.svg"

cd "$WORK"
for tool in linuxdeploy linuxdeploy-plugin-qt; do
	[ -x "$tool-x86_64.AppImage" ] || {
		curl -fsSL -o "$tool-x86_64.AppImage" \
			"https://github.com/linuxdeploy/$tool/releases/download/continuous/$tool-x86_64.AppImage"
		chmod +x "$tool-x86_64.AppImage"
	}
done

export APPIMAGE_EXTRACT_AND_RUN=1
export QMAKE="$QT_ROOT_DIR/bin/qmake"
export EXTRA_PLATFORM_PLUGINS="libqwayland-egl.so;libqwayland-generic.so"

# Wayland: the platform plugin alone isn't enough. Without the client buffer
# integrations (wayland-egl) Qt falls back to no GPU and QQuickWidget / QRhi fail.
EXTRA_DEPS=()
for d in wayland-graphics-integration-client wayland-decoration-client wayland-shell-integration; do
	if [ -d "$QT_ROOT_DIR/plugins/$d" ]; then
		mkdir -p "$APPDIR/usr/plugins"
		cp -a "$QT_ROOT_DIR/plugins/$d" "$APPDIR/usr/plugins/"
		EXTRA_DEPS+=(--deploy-deps-only "$APPDIR/usr/plugins/$d")
	fi
done

# NSS: Chromium links libnss3 (bundled) but dlopens libsoftokn3/libfreeblpriv3 at
# runtime. If those aren't next to the bundled libnss3, the host's newer ones load
# and fail on symbol versions (NSSUTIL_3.108 not found), which kills the share
# window. Ship the matching modules both beside libnss3 and in nss/ (Debian layout).
NSS_SRC=""
for d in /usr/lib/x86_64-linux-gnu/nss /usr/lib/x86_64-linux-gnu; do
	[ -e "$d/libsoftokn3.so" ] && { NSS_SRC="$d"; break; }
done
[ -n "$NSS_SRC" ] || { echo "libsoftokn3.so not found (install libnss3)" >&2; exit 1; }
mkdir -p "$APPDIR/usr/lib/nss"
for f in libsoftokn3 libfreeblpriv3 libfreebl3 libnssdbm3; do
	for ext in so chk; do
		[ -e "$NSS_SRC/$f.$ext" ] || continue
		cp -L "$NSS_SRC/$f.$ext" "$APPDIR/usr/lib/nss/"
		cp -L "$NSS_SRC/$f.$ext" "$APPDIR/usr/lib/"
	done
done
EXTRA_DEPS+=(--deploy-deps-only "$APPDIR/usr/lib/nss")

./linuxdeploy-x86_64.AppImage --appdir "$APPDIR" \
	"${EXTRA_DEPS[@]}" \
	--executable "$APPDIR/usr/bin/mumble" \
	--executable "$APPDIR/usr/bin/share-helper" \
	--desktop-file "$WORK/$NAME.desktop" \
	--icon-file "$WORK/$NAME.svg" \
	--plugin qt

echo "==> sanity checks"
for f in usr/bin/mumble usr/bin/share-helper; do
	if ldd "$APPDIR/$f" | grep -q "not found"; then
		ldd "$APPDIR/$f" | grep "not found"
		echo "missing libraries for $f" >&2
		exit 1
	fi
done
ls "$APPDIR"/usr/lib/libprotobuf* >/dev/null
find "$APPDIR" -name QtWebEngineProcess -type f | grep -q . || { echo "QtWebEngineProcess not bundled" >&2; exit 1; }
[ -e "$APPDIR/usr/lib/libsoftokn3.so" ] || { echo "NSS softokn not bundled" >&2; exit 1; }
ls "$APPDIR"/usr/plugins/wayland-graphics-integration-client/*egl* >/dev/null 2>&1 \
	|| { echo "wayland-egl client integration not bundled" >&2; exit 1; }
grep -c -a pw_stream_new "$APPDIR"/usr/lib/libQt6WebEngineCore.so.6 >/dev/null \
	|| { echo "bundled QtWebEngine has no PipeWire" >&2; exit 1; }

echo "==> tar.gz"
STAGE="$WORK/stage/$NAME"
rm -rf "$WORK/stage" && mkdir -p "$STAGE"
cp -a "$APPDIR"/. "$STAGE"/
cat > "$STAGE/$NAME" <<'EOF'
#!/bin/sh
# Start Mumble (screen share) from this folder.
exec "$(dirname "$(readlink -f "$0")")/AppRun" "$@"
EOF
chmod 755 "$STAGE/$NAME"
cat > "$STAGE/install-desktop-entry.sh" <<'EOF'
#!/bin/sh
# Add "Mumble (screen share)" to your app launcher and make it open mumble:// links.
# Run it again if you move this folder.
set -e
dir="$(dirname "$(readlink -f "$0")")"
apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
icons="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"
mkdir -p "$apps" "$icons"
cp "$dir/mumble-share.svg" "$icons/mumble-share.svg"
sed "s|^Exec=.*|Exec=\"$dir/mumble-share\" %U|" "$dir/mumble-share.desktop" > "$apps/mumble-share.desktop"
command -v update-desktop-database >/dev/null && update-desktop-database "$apps" || true
command -v xdg-mime >/dev/null && xdg-mime default mumble-share.desktop x-scheme-handler/mumble || true
echo "Added $apps/mumble-share.desktop"
EOF
chmod 755 "$STAGE/install-desktop-entry.sh"
cat > "$STAGE/README.txt" <<'EOF'
Mumble (screen share), portable Linux build

  ./mumble-share                 start Mumble
  ./install-desktop-entry.sh     add it to your app launcher (optional)

Needs glibc 2.39 or newer (Ubuntu 24.04+, Debian 13+, Fedora 40+, Mint 22+, Arch,
openSUSE Tumbleweed). Screen sharing on Wayland goes through the desktop portal
(xdg-desktop-portal plus your desktop's backend) and PipeWire, which modern desktops
already have.
EOF
tar -C "$WORK/stage" -czf "$OUT/$NAME-$VERSION-linux-x86_64.tar.gz" "$NAME"

echo "==> AppImage"
export LDAI_OUTPUT="$OUT/Mumble_Screen_Share-$VERSION-x86_64.AppImage"
export OUTPUT="$LDAI_OUTPUT"
./linuxdeploy-x86_64.AppImage --appdir "$APPDIR" --output appimage

ls -la "$OUT"
