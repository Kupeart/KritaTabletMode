#!/bin/bash
# Open the self-built Krita (with the future Tablet Mode C++ plugin) from the krita-dev container.
# Usage:  ~/krita-port/run-dev-krita.sh            -> open Krita
#         ~/krita-port/run-dev-krita.sh build      -> rebuild Krita after code changes, then open it
# Software OpenGL (the container cannot use the NVIDIA card): fine for UI work, slower brushes.
D="docker"; groups | grep -qw docker || D="sg docker -c"
run() { if [ "$D" = "docker" ]; then docker "$@"; else sg docker -c "docker $(printf '%q ' "$@")"; fi; }

run start krita-dev >/dev/null 2>&1
if [ "$1" = "build" ]; then
    run exec krita-dev bash -lc '~/persistent/build-krita.sh' || { echo "BUILD FAILED"; exit 1; }
fi
run exec krita-dev bash -lc 'source ~/devenv.inc; export LIBGL_ALWAYS_SOFTWARE=1; exec krita'
