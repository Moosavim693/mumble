# Build environment for the portable Linux bundle (AppImage + tar.gz).
# Ubuntu 24.04 = glibc 2.39, the oldest glibc the bundle supports. Same base as CI.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
      build-essential cmake ninja-build git curl ca-certificates xz-utils zstd file patch pkg-config \
      python3 python3-pip python3-venv python3-html5lib ccache gperf bison flex nodejs \
      # QtWebEngine (Chromium) with PipeWire
      libpipewire-0.3-dev libglib2.0-dev libnss3-dev libdbus-1-dev libfontconfig1-dev libfreetype-dev \
      libx11-dev libx11-xcb-dev libxcomposite-dev libxcursor-dev libxdamage-dev libxext-dev libxfixes-dev \
      libxi-dev libxrandr-dev libxrender-dev libxss-dev libxtst-dev libxkbfile-dev libxshmfence-dev \
      libxkbcommon-dev libxkbcommon-x11-dev libxcb-dri3-dev libepoxy-dev libdrm-dev libgbm-dev libegl-dev \
      libgl-dev libasound2-dev libpulse-dev libcups2-dev libpci-dev libudev-dev libssl-dev \
      # Mumble client
      libprotobuf-dev protobuf-compiler libpoco-dev libboost-dev libopus-dev libsndfile1-dev \
      # what linuxdeploy needs to inspect the Qt plugins
      libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 libxcb-xinerama0 \
      libxcb-xkb1 libxcb-shape0 libxcb-randr0 libxcb-render0 libxcb-shm0 libxcb-sync1 libxcb-xfixes0 \
      libxcb-util1 libxcb-glx0 libxcb-xinput0 libxkbcommon-x11-0 libsm6 libice6 \
      libwayland-client0 libwayland-cursor0 libwayland-egl1 \
    && rm -rf /var/lib/apt/lists/*

# aqtinstall fetches qt.io's Qt (the base we build QtWebEngine on)
RUN python3 -m venv /opt/aqt && /opt/aqt/bin/pip install --no-cache-dir aqtinstall
