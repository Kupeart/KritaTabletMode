#!/bin/bash
# Build Krita (with our tabletmode plugin) inside the krita-dev container.
# Usage (inside the container):  ~/persistent/build-krita.sh [configure]
#   configure  - run cmake first (needed the first time, or after CMakeLists changes)
# Build type RelWithDebInfo, no unit tests: much faster than the env's default Debug+tests,
# and still gives readable backtraces.
source ~/devenv.inc               # before set -e: its prepend() returns 1 for folders not built yet
set -e

SRC=~/persistent/krita
BUILD=~/persistent/build          # in persistent/, so it survives a container rebuild
JOBS=${JOBS:-6}                   # 16 GB RAM: 6 compile jobs at most

mkdir -p "$BUILD"
cd "$BUILD"

if [ "$1" = "configure" ] || [ ! -f "$BUILD/build.ninja" ]; then
    cmake -G Ninja \
          -DCMAKE_INSTALL_PREFIX="$KRITADIR" \
          -DCMAKE_BUILD_TYPE=RelWithDebInfo \
          -DBUILD_TESTING=OFF \
          -DKRITA_DEVS=OFF \
          -DHIDE_SAFE_ASSERTS=ON \
          -DPYQT_SIP_DIR_OVERRIDE=$HOME/appimage-workspace/deps/usr/share/sip \
          "$SRC"
fi

time ninja -j "$JOBS" install
echo "BUILD OK"
