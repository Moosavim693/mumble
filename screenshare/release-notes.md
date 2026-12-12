Mumble 1.6 with one-click screen sharing. Needs a server running [mumble-share](https://github.com/Moosavim693/mumble-share); on other servers it's a normal Mumble client.

## Downloads

| File | System | How to run |
|---|---|---|
| `Mumble_Screen_Share-{VERSION}-x86_64.AppImage` | Linux, glibc 2.39+ (Ubuntu 24.04+, Debian 13+, Fedora 40+, Arch, ...) | `chmod +x` it, then run it. Needs FUSE. |
| `mumble-share-{VERSION}-linux-x86_64.tar.gz` | Same, no FUSE needed | Extract, run `mumble-share/mumble-share`. `install-desktop-entry.sh` adds it to your app menu. |
| `mumble-share-{VERSION}-windows-x64-setup.exe` | Windows 10/11, 64-bit | Run it. Installs to `C:\Program Files\Mumble\client`, replacing a regular Mumble 1.5 or older, and keeps your settings, certificate and favorites. |
| `mumble-share-{VERSION}-windows-x64.zip` | Same, no install | Extract anywhere, run `mumble-share\mumble.exe`. Keep the `share-helper` folder next to it. |
| `SHA256SUMS` | | Checksums for the files above |

The Windows build isn't code-signed yet, so SmartScreen warns on first start: **More info → Run anyway**.

## Good to know

- It keeps its own settings, separate from a stock Mumble. The first start copies your stock Mumble settings, certificate and favorites, so you keep your identity on servers.
- The Windows installer uses Mumble's own upgrade code, so later versions of this installer update it in place. A newer official Mumble installer would replace it again.
- On Linux Wayland, sharing goes through your desktop's screen-share portal (`xdg-desktop-portal` plus your desktop's backend).
- Server setup, how it works and troubleshooting: [wiki](https://github.com/Moosavim693/mumble-share/wiki).
