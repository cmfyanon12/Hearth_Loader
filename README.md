# Hearth Loader

An open-source mod loader for **Exanima 0.9.5.2 (64-bit)**, by ColtonDev.

- Loads mods from `HearthLoader\Mods` when the game starts.
- **F10** opens a settings menu inside the game, with a tab for every mod.
- Mods can add settings, key bindings, buttons, their own menu tabs and on-screen messages.
- Mods can be switched on or off from the menu.

## Install (players)

**Download:**
- ModHold: https://modholdmods.com/g/exanima/mods/2831/hearth-loader
- Nexus Mods: https://www.nexusmods.com/exanima/mods/26

Get the main file (`HearthLoader-<version>.zip`). The optional SDK file is the same loader plus the modding kit and source.

Put the zip's contents in the Exanima folder (the one with `Exanima.exe`):

```
winmm.dll                          starts the loader with the game
HearthLoader\HearthCore.dll        the loader
```

The full player guide is in [docs/HearthLoader-README.txt](docs/HearthLoader-README.txt).

## Build

You need MinGW-w64, the 64-bit Windows C compiler.

- **Linux:** install `mingw-w64` and run `./build.sh`
- **Windows:** install MSYS2. In the UCRT64 shell, run
  `pacman -S mingw-w64-ucrt-x86_64-gcc`, then `CC=gcc ./build.sh`

```
./build.sh        builds into build/, laid out like a player install
./build.sh zip    also makes the player zip and the SDK zip
```

The version number comes from `HEARTH_VERSION` in `src/core.h`.

## Folders

```
src/        the loader's code
sdk/        hearth_sdk.h (the mod interface) and the modding guide
sdk/example the HelloHearth example mod
docs/       the player readme that goes in the release zips
build.sh    builds everything and packs the release
```

## Writing mods

Start with [sdk/Hearth-Modding-Guide.txt](sdk/Hearth-Modding-Guide.txt). It walks you from nothing to a working mod, using the example in `sdk/example`.
The full reference is [sdk/hearth_sdk.h](sdk/hearth_sdk.h).

## How it works

- Exanima loads `winmm.dll` from its own folder. Hearth's `winmm.dll` passes every call on to the real Windows one.
- It briefly takes over the game's start point, so mods start before any game code runs.
- The menu is drawn with OpenGL just before each frame is shown.
- The loader checks every hook against the game code and refuses clashes between mods.

## AI disclosure

AI assisted. AI was used to restructure my existing hand-written code so it would be easier to understand for new modders. AI was also used to find bugs throughout development, and to help with formatting the user guides.

## License

MIT. See [LICENSE](LICENSE).
