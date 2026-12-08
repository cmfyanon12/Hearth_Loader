#!/bin/sh
# Builds Hearth Loader and lays it out the way players install it.
#   ./build.sh          build into build/
#   ./build.sh zip      also make the player zip and the SDK zip
# Needs MinGW-w64 (x86_64-w64-mingw32-gcc). On Windows, use MSYS2 and set
# CC=gcc if your compiler has the short name.
set -e
cd "$(dirname "$0")"
CC="${CC:-x86_64-w64-mingw32-gcc}"
CF="-O2 -Wall -Wextra -Wno-format -Wno-cast-function-type -shared -static-libgcc -s"
VER=$(sed -n 's/.*HEARTH_VERSION L"\(.*\)".*/\1/p' src/core.h)
OUT=build
H=$OUT/HearthLoader
rm -rf "$OUT"
mkdir -p "$H/SDK/Example" "$H/Source" "$H/AddressLibrary"

echo "Building Hearth Loader $VER"
# Build inside src/ with the plain file names: the linker picks each DLL's
# load address from its output name, so this matches the released DLLs.
(
    cd src
    $CC $CF -I../sdk -o winmm.dll winmm_proxy.c winmm_stubs.S winmm.def
    $CC $CF -I../sdk -o HearthCore.dll core.c settings.c hooks.c ui.c overlay.c \
        assets.c keys.c addrlib.c content.c -lcomctl32 -lgdi32 -luser32 -lshell32 -lwinmm
)
mv src/winmm.dll "$OUT/"
mv src/HearthCore.dll "$H/"
(
    cd sdk/example
    $CC -O2 -shared -static-libgcc -s -I.. -o HelloHearth.dll HelloHearth.c -luser32
)
mv sdk/example/HelloHearth.dll "$H/SDK/Example/"

cp docs/HearthLoader-README.txt "$H/"
cp AddressLibrary/* "$H/AddressLibrary/"
cp LICENSE "$H/LICENSE.txt"
cp sdk/hearth_sdk.h sdk/Hearth-Modding-Guide.txt "$H/SDK/"
cp sdk/hearth_sdk.h sdk/example/HelloHearth.c sdk/example/HelloHearth.hearth.ini "$H/SDK/Example/"
cp src/*.c src/*.h src/*.S src/*.def src/build.sh sdk/hearth_sdk.h "$H/Source/"

if [ "$1" = "zip" ]; then
    # Player download: just the loader.
    (cd "$OUT" && zip -qr "../HearthLoader-$VER.zip" winmm.dll \
        HearthLoader/HearthCore.dll \
        HearthLoader/HearthLoader-README.txt HearthLoader/LICENSE.txt \
        HearthLoader/AddressLibrary)
    # SDK download: the loader plus the modding kit and source.
    (cd "$OUT" && zip -qr "../HearthLoader-SDK-$VER.zip" winmm.dll HearthLoader)
    echo "Made HearthLoader-$VER.zip and HearthLoader-SDK-$VER.zip"
fi
echo "Done: $OUT/"
