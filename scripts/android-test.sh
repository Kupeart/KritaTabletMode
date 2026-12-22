#!/bin/bash
# Helper for testing the Android build in the emulator (start it first with ~/krita-port/run-emulator.sh).
#   android-test.sh install            install the newest debug APK (org.krita.debug, next to any other Krita)
#   android-test.sh start              clear the log, start Krita, wait until Tablet Mode reports "on"
#   android-test.sh shot NAME          screenshot of the emulator screen -> ~/krita-port/android-shots/NAME.png
#   android-test.sh tap X Y            finger tap at screen pixels (2880 x 1800 landscape)
#   android-test.sh swipe X1 Y1 X2 Y2 [ms]   finger drag
#   android-test.sh pen X1 Y1 X2 Y2 [ms]     pen (stylus) drag
#   android-test.sh log                Tablet Mode lines and crashes from the Android log
#   android-test.sh stop               close Krita
# Real tablet over USB (MovinkPad): put DEV=tablet in front, e.g.  DEV=tablet ./android-test.sh install
#   -> talks to the USB device instead of the emulator and installs the arm64 APK.
ADB=$HOME/krita-port/android-sdk/platform-tools/adb
PKG=org.krita.debug
OUT=$HOME/krita-port/android-shots
mkdir -p "$OUT"
WORK=android-work
if [ "$DEV" = tablet ]; then
    WORK=android-work-arm64
    ANDROID_SERIAL=$("$ADB" devices | awk 'NR>1 && $2=="device" && $1 !~ /^emulator-/ {print $1; exit}')
    [ -n "$ANDROID_SERIAL" ] || { echo "no tablet found: connect it by USB, allow USB debugging on its screen, then run: $ADB devices"; exit 1; }
    export ANDROID_SERIAL
    echo "tablet: $ANDROID_SERIAL"
elif [ -z "$ANDROID_SERIAL" ]; then
    E=$("$ADB" devices | awk 'NR>1 && $2=="device" && $1 ~ /^emulator-/ {print $1; exit}')
    [ -n "$E" ] && export ANDROID_SERIAL=$E
fi
case "$1" in
install)
    APK=$(ls -t "$HOME"/krita-port/krita-android-env/persistent/$WORK/_packaging/*.apk 2>/dev/null | head -1)
    [ -n "$APK" ] || { echo "no APK built yet"; exit 1; }
    echo "installing $APK"
    "$ADB" install -r "$APK"
    ;;
start)
    "$ADB" logcat -c
    "$ADB" shell am start -n "$PKG/org.krita.android.MainActivity"
    for i in $(seq 1 90); do
        if "$ADB" logcat -d | grep -q "TabletMode: on"; then echo "Tablet Mode on after ~$((i * 2)) s"; exit 0; fi
        if "$ADB" logcat -d | grep -qE "FATAL EXCEPTION|Fatal signal"; then echo "CRASH"; "$0" log; exit 2; fi
        sleep 2
    done
    echo "no 'TabletMode: on' within 180 s"; exit 1
    ;;
shot)
    "$ADB" exec-out screencap -p > "$OUT/${2:-shot}.png" && echo "$OUT/${2:-shot}.png"
    ;;
tap)
    "$ADB" shell input touchscreen tap "$2" "$3"
    ;;
swipe)
    "$ADB" shell input touchscreen swipe "$2" "$3" "$4" "$5" "${6:-600}"
    ;;
pen)
    "$ADB" shell input stylus swipe "$2" "$3" "$4" "$5" "${6:-600}"
    ;;
log)
    "$ADB" logcat -d | grep -E "TabletMode|FATAL|Fatal signal|AndroidRuntime|DEBUG   :" | tail -${2:-40}
    ;;
stop)
    "$ADB" shell am force-stop "$PKG"
    ;;
*)
    sed -n 2,11p "$0"
    ;;
esac
