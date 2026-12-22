#!/bin/bash
# Compile single Tablet Mode object files: tm-obj.sh TmKapi TmTheme ...
source ~/devenv.inc >/dev/null 2>&1
cd ~/persistent/build || exit 1
targets=""
for f in "$@"; do targets="$targets plugins/extensions/tabletmode/CMakeFiles/kritatabletmode.dir/$f.cpp.o"; done
ninja -k 0 $targets 2>&1 | grep -E "error:|Error:" | sed 's#/home/appimage/persistent/krita/plugins/extensions/tabletmode/##' | head -${MAXERR:-60}
echo "done"
