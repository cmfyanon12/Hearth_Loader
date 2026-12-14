#!/bin/sh
# Builds Hearth Loader with MinGW-w64 (x86_64-w64-mingw32-gcc).
# Run it from this folder. hearth_sdk.h is found next to the code or in ../sdk.
# "./build.sh" makes the full build (GitHub/ModHold release) here.
# "./build.sh nexus" makes the Nexus build (no ModHold button) in the nexus folder.
set -e
CF="-O2 -Wall -Wextra -shared -static-libgcc -s -I../sdk"
OUT=.
if [ "$1" = nexus ]; then CF="$CF -DHEARTH_NEXUS=1"; OUT=nexus; mkdir -p nexus; fi
x86_64-w64-mingw32-gcc $CF -o $OUT/winmm.dll winmm_proxy.c winmm_stubs.S winmm.def
x86_64-w64-mingw32-gcc $CF -o $OUT/HearthCore.dll core.c settings.c hooks.c ui.c overlay.c assets.c keys.c addrlib.c content.c -lcomctl32 -lgdi32 -luser32 -lshell32 -lwinmm
