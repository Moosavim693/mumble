# Screenshare fork

This branch (`screenshare`) adds one-click screen sharing to Mumble. It's based on upstream `v1.6.0-alpha2` (Qt 6). Server side, share page and plan: [Moosavim693/mumble-share](https://github.com/Moosavim693/mumble-share).

Fork-specific code lives in `screenshare/`, `.github/workflows/screenshare.yml` and `src/mumble/ScreenShare.*` (+ `screenshare.qrc`, icons). Upstream files only get small hooks marked `m_screenShare` in `MainWindow.{h,cpp}`, `Messages.cpp` and `src/mumble/CMakeLists.txt`, so rebasing onto newer upstream tags stays easy.

## Pieces

| Piece | Where | Build |
|---|---|---|
| Mumble client (fork) | repo root | static, upstream scripts (`client` job) |
| share-helper | `screenshare/share-helper/` | Qt 6.9 shared + QtWebEngine (`share-helper` job) |

Why two binaries: upstream supports only static builds on Windows, and QtWebEngine can't be linked statically. The Mumble client launches `share-helper` and drives it over a local socket.

## share-helper

```
share-helper --test          built-in getDisplayMedia() test page
share-helper --url <https>   open any https page (capture is allowed for that origin only)
share-helper                 show the idle page and wait for commands
share-helper --background    start hidden and wait for commands (how Mumble starts it)
```

IPC: local socket `mumble-share-helper-<user>` (same OS user only), newline-delimited JSON.

Mumble → helper:
```json
{"cmd":"open","pageUrl":"https://DOMAIN/share/","mode":"share","livekitUrl":"wss://lk.DOMAIN","token":"<jwt>"}
{"cmd":"close"}
{"cmd":"raise"}
```
Helper → Mumble:
```json
{"event":"started","data":{}}
{"event":"stopped","data":{}}
{"event":"viewers","data":{"count":3}}
{"event":"closed","data":{}}
{"event":"error","data":{"reason":"..."}}
```

The page gets `window.shareBridge.notify(type, json)` through QWebChannel. It fires a `sharebridgeready` event on `window` when the bridge is ready.

## How the client finds the server

The token service adds `<!-- mumble-share:https://DOMAIN -->` to Murmur's welcome text (invisible in stock clients). When the client sees it, the **Share screen** and **Watch screens** toolbar buttons turn on. Clicking one:

1. `POST /api/challenge {session}`. The server sends this session a private `lkauth:<code>` message over Ice; the client hides it.
2. `POST /api/token {session, code}` returns a LiveKit token for room `ch-<channel>`.
3. The client starts `share-helper --background` if it isn't running (next to the `mumble` binary, in `PATH`, or `MUMBLE_SHARE_HELPER`) and sends it `open`.

Channel announcements ("X started sharing…") get their browser link rewritten to `mumble-share:watch`, which opens the viewer in share-helper. Moving channels re-joins the new room when watching and stops a share.

## Building the client on Linux (Arch / Omarchy)

```bash
git clone --recursive -b screenshare https://github.com/Moosavim693/mumble.git
cd mumble && ./screenshare/build-linux.sh
```

Builds both binaries against the system Qt, installs them to `~/.local/opt/mumble-share/` and adds a "Mumble (screen share)" launcher.

## Portable Linux build (AppImage + tar.gz) in Docker

Builds the same universal bundle as CI inside an Ubuntu 24.04 container (docker or podman), so your own system's packages don't matter:

```bash
git clone --recursive -b screenshare https://github.com/Moosavim693/mumble.git
cd mumble && ./screenshare/docker/build.sh
```

Output: `dist/Mumble_Screen_Share-<sha>-x86_64.AppImage` and `dist/mumble-share-<sha>-linux-x86_64.tar.gz`. The first run needs Qt WebEngine with PipeWire: the script downloads the CI-built one when it's published, otherwise it compiles it (hours, ~40 GB in `~/.cache/mumble-share-build`, ~2 GB RAM per job; re-run to resume). `BUILD_QTWEBENGINE=1` forces the local compile, `JOBS=N` limits parallel jobs.

## Releasing

Push a `share-v*` tag and CI builds and publishes a GitHub release: the Linux AppImage and tar.gz, a portable Windows zip (Mumble plus `share-helper\`), and `SHA256SUMS`. Or let your machine drive it:

```bash
screenshare/release.sh share-v0.1.0                # tag, wait for CI, publish with your gh login
screenshare/release.sh share-v0.1.0 --local-linux  # build the Linux files here in Docker instead
```

The script works even when the workflow's token can't publish: it downloads CI's `release-files` artifact and uploads with your own `gh` login. Release notes come from `screenshare/release-notes.md`.

## Linux and Wayland

qt.io's prebuilt QtWebEngine (the one CI bundles in the AppImage) is built **without PipeWire**, so it can't capture the screen on Wayland. Distro packages usually have it (Arch: `-DQT_FEATURE_webengine_webrtc_pipewire=ON`). Until there's a Flatpak, build against your system Qt on Wayland:

```bash
# Arch / Omarchy (Hyprland)
sudo pacman -S --needed qt6-webengine qt6-wayland cmake ninja git pipewire xdg-desktop-portal-hyprland
git clone --depth 1 -b screenshare https://github.com/Moosavim693/mumble.git
cmake -S mumble/screenshare/share-helper -B share-helper-build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build share-helper-build
./share-helper-build/share-helper --test
```

The AppImage still works on X11.

## Phase 0 checklist

Run `share-helper --test` from the CI artifact and fill this in:

| Platform | Picker shows | Capture works | Audio track | Notes |
|---|---|---|---|---|
| Windows 10/11 | | | | |
| Linux X11 | | | | |
| Linux Wayland (GNOME) | | | | |
| Linux Wayland (KDE) | | | | |
| Linux Wayland (Hyprland, Omarchy), Arch qt6-webengine (Chromium 140) | ✅ | ✅ 1920×1600 @ 30 fps | none (expected: loopback audio is Windows-only in Qt) | 2026-12-11. CI AppImage (qt.io Qt, no PipeWire) can't capture here |
