#!/bin/bash
# Start the Android emulator that stands in for the MovinkPad Pro 14 (2880 x 1800, 240 dpi, Android 15).
# Usage: ~/krita-port/run-emulator.sh [-wipe-data] [other emulator options]
export ANDROID_SDK_ROOT=$HOME/krita-port/android-sdk ANDROID_HOME=$HOME/krita-port/android-sdk
export ANDROID_AVD_HOME=$HOME/krita-port/android-avd
exec "$ANDROID_SDK_ROOT/emulator/emulator" -avd MovinkPad14 -no-boot-anim -no-snapshot-save "$@"
