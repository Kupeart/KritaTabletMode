#!/bin/bash
# Build Krita (with the tabletmode plugin) for Android and make a debug APK, inside the krita-android container.
# Usage (inside the container):  ~/persistent/build-android.sh [configure | quick]
#   quick = compile, then only re-run Gradle (after one full build); full packaging otherwise
# ABI: x86_64 for the emulator (default), arm64-v8a for the tablet (needs its own deps: stage 4).
# The build folder lives in ~/persistent/android-work (survives a container rebuild); Krita's packaging script
# expects it at ~/appimage-workspace/krita, so that is a link.
source /var/lib/ci-files/setup-environment.sh
export KDECI_ANDROID_ABI=${ABI:-x86_64}
export KDECI_WORKDIR_PATH=/home/appimage/appimage-workspace
export KDECI_SHARED_INSTALL_PATH=/home/appimage/appimage-workspace/deps/usr
export KRITACI_ANDROID_PACKAGE_TYPE=debug
export KDECI_SKIP_ECM_ANDROID_TOOLCHAIN=True
# what Krita's CI environment sets (deps/env, written for the host paths): the same, for the container
export PKG_CONFIG_PATH=$KDECI_SHARED_INSTALL_PATH/lib/pkgconfig:$KDECI_SHARED_INSTALL_PATH/share/pkgconfig
export CMAKE_PREFIX_PATH=$KDECI_SHARED_INSTALL_PATH
set -e
[ -e "$KDECI_WORKDIR_PATH/krita" ] || ln -s "$HOME/persistent/android-work" "$KDECI_WORKDIR_PATH/krita"
BUILD=$KDECI_WORKDIR_PATH/krita/_build
JOBS=${JOBS:-6}                   # 16 GB RAM: 6 compile jobs at most
mkdir -p "$BUILD"
cd "$BUILD"
if [ "$1" = "configure" ] || [ ! -f "$BUILD/build.ninja" ]; then
    cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DHIDE_SAFE_ASSERTS=ON -DBUILD_TESTING=OFF \
          -DCMAKE_INSTALL_PREFIX="$KDECI_SHARED_INSTALL_PATH" \
          -DCMAKE_TOOLCHAIN_FILE="$HOME/persistent/deps/krita-deps-management/tools/android-toolchain-krita.cmake" \
          -DANDROID_ENABLE_STDIO_FORWARDING=ON \
          "$HOME/persistent/krita"
fi
time ninja -j "$JOBS" install
if [ "$1" = "quick" ] && [ -x "$BUILD/krita_build_apk/gradlew" ]; then
    # after the first full packaging: only re-run Gradle on the existing APK folder (minutes, not 10+)
    export ANDROID_ABI=$KDECI_ANDROID_ABI KRITA_INSTALL_PREFIX=$KDECI_SHARED_INSTALL_PATH
    (cd "$BUILD/krita_build_apk" && ./gradlew assembleDebug)
    mkdir -p "$KDECI_WORKDIR_PATH/krita/_packaging"
    cp "$BUILD/krita_build_apk/build/outputs/apk/debug/"*.apk "$KDECI_WORKDIR_PATH/krita/_packaging/"
else
    python3 "$HOME/persistent/krita/build-tools/ci-scripts/build-android-package.py"
fi
ls -la "$KDECI_WORKDIR_PATH/krita/_packaging/"*.apk
echo "ANDROID BUILD OK"
