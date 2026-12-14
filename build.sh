#!/bin/sh
# Builds Hearth Loader and lays it out the way players install it.
#   ./build.sh          build into build/
#   ./build.sh zip      also make the player zip, the Nexus zip and the SDK zip
#                       (the Nexus build is the same loader without the ModHold
#                       link button: HEARTH_NEXUS=1, see src/core.h)
# Needs MinGW-w64 (x86_64-w64-mingw32-gcc). On Windows, use MSYS2 and set
# CC=gcc if your compiler has the short name.
set -e
cd "$(dirname "$0")"
CC="${CC:-x86_64-w64-mingw32-gcc}"
CF="-O2 -Wall -Wextra -shared -static-libgcc -s"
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
cp sdk/hearth_sdk.h sdk/Hearth-Modding-Guide.txt docs/HOOKS.md "$H/SDK/"
cp sdk/hearth_sdk.h sdk/example/HelloHearth.c sdk/example/HelloHearth.hearth.ini "$H/SDK/Example/"
cp src/*.c src/*.h src/*.S src/*.def src/build.sh sdk/hearth_sdk.h "$H/Source/"

if [ "$1" = "zip" ]; then
    # Player download: just the loader (the readme ships in the SDK download).
    (cd "$OUT" && zip -qr "../HearthLoader-$VER.zip" winmm.dll \
        HearthLoader/HearthCore.dll HearthLoader/LICENSE.txt \
        HearthLoader/AddressLibrary)
    # Nexus download: the same, built with HEARTH_NEXUS=1.
    N=$OUT/nexus
    mkdir -p "$N/HearthLoader"
    (
        cd src
        $CC $CF -DHEARTH_NEXUS=1 -I../sdk -o HearthCore.dll core.c settings.c hooks.c ui.c overlay.c \
            assets.c keys.c addrlib.c content.c -lcomctl32 -lgdi32 -luser32 -lshell32 -lwinmm
    )
    mv src/HearthCore.dll "$N/HearthLoader/"
    cp "$OUT/winmm.dll" "$N/"
    cp -r "$H/AddressLibrary" "$H/LICENSE.txt" "$N/HearthLoader/"
    (cd "$N" && zip -qr "../../HearthLoader-$VER-Nexus.zip" winmm.dll HearthLoader)
    # SDK download: the loader plus the modding kit, readme and source.
    (cd "$OUT" && zip -qr "../HearthLoader-SDK-$VER.zip" winmm.dll HearthLoader)
    echo "Made HearthLoader-$VER.zip, HearthLoader-$VER-Nexus.zip and HearthLoader-SDK-$VER.zip"
fi
echo "Done: $OUT/"
