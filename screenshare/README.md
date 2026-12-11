# Screenshare fork

This branch (`screenshare`) adds one-click screen sharing to Mumble. It's based on upstream `v1.6.0-alpha2` (Qt 6). Server side, share page and plan: [Moosavim693/mumble-share](https://github.com/Moosavim693/mumble-share).

Everything fork-specific lives under `screenshare/` plus `.github/workflows/screenshare.yml`, so rebasing onto newer upstream tags stays easy.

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
share-helper                 wait for commands from Mumble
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
