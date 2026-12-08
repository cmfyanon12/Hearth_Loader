#!/bin/sh
# Builds Hearth Loader with MinGW-w64 (x86_64-w64-mingw32-gcc).
# Run it from this folder. hearth_sdk.h is found next to the code or in ../sdk.
set -e
CF="-O2 -Wall -Wextra -Wno-format -Wno-cast-function-type -shared -static-libgcc -s -I../sdk"
x86_64-w64-mingw32-gcc $CF -o winmm.dll winmm_proxy.c winmm_stubs.S winmm.def
x86_64-w64-mingw32-gcc $CF -o HearthCore.dll core.c settings.c hooks.c ui.c overlay.c assets.c keys.c addrlib.c content.c -lcomctl32 -lgdi32 -luser32 -lshell32 -lwinmm
