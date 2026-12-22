#!/bin/bash
# Run the Tablet Mode tests inside the krita-dev container, on a virtual screen (nothing appears on the
# real screen). Usage (inside the container):  ~/persistent/run-tests.sh [test module, default tm_stage1]
# Krita starts normally with a throwaway profile (the tests never touch the settings of the Krita you open
# by hand); the small "tmtest" Python plugin runs the test module once the window is up, then quits.
source ~/devenv.inc
export LIBGL_ALWAYS_SOFTWARE=1
export DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent   # no desktop link: else the menu bar moves to a global menu
TESTS=$HOME/persistent/krita/plugins/extensions/tabletmode/tests
export PYTHONPATH=$PYTHONPATH:$TESTS
export TM_TEST=${1:-tm_stage1}
PROFILE=/tmp/tm-test-profile
rm -rf "$PROFILE"
mkdir -p "$PROFILE/config" "$PROFILE/data/krita/pykrita"
cp -r "$TESTS/harness/." "$PROFILE/data/krita/pykrita/"
cat > "$PROFILE/config/kritarc" <<RC
[python]
enable_tmtest=true

[tablet_mode]
start_on=false
RC
export XDG_CONFIG_HOME="$PROFILE/config" XDG_DATA_HOME="$PROFILE/data"
timeout 300 xvfb-run -a -s "-screen 0 1920x1200x24" krita --nosplash > /tmp/tm-test.log 2>&1
rc=$?
grep -E "^(PASS|FAIL|RESULT|note|Traceback|  File|[A-Za-z]*Error)" /tmp/tm-test.log
echo "exit $rc  (0 = all passed, 1 = some failed, 2 = the test itself broke, 124 = timeout, 139 = crash; full log /tmp/tm-test.log)"
