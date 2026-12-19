# Hearth Loader

A mod loader for Exanima 0.9.5.2 (64-bit). It loads your mods when the game starts and gives each one a tab in an in-game settings menu. Press F10 and there it is. Change settings, rebind keys, turn mods off, all without leaving the game or opening a single .ini file. (You still can. I won't stop you.)

Mods can also add buttons, their own menu tabs and little messages at the top of the screen. There's obviously A LOT more capability, I'm actively working on maintaining this tool in my free time. If you want a feature added, please message me on Nexus Mods or Modholdmods. If you have a mod that you would like compatability with, I'd be happy to take a look at it! 

**Heads up:** Hearth is still experimental, which is why it isn't at 1.0 yet. Things can change or break between versions, and that includes how mods talk to the loader. A full 1.0 release is coming once it's feature complete.

## Installing

Get it from ModHold or Nexus:

- ModHold: https://modholdmods.com/g/exanima/mods/2831/hearth-loader
- Nexus: https://www.nexusmods.com/exanima/mods/26

You want `HearthLoader-<version>.zip`. There's also an SDK download, which is the same loader plus the modding kit and source. If you just want to play, skip it.

Unzip it into your Exanima folder, the one with `Exanima.exe` in it. You should end up with:

- `winmm.dll`
- `HearthLoader\HearthCore.dll`
- `HearthLoader\AddressLibrary\` (where everything lives in your game version)

Start the game and hit F10. Menu shows up? You're done. Go get beaten up in a basement.

No menu? Look in `HearthLoader\Logs`, the log usually says why. The longer player guide is in [docs/HearthLoader-README.txt](docs/HearthLoader-README.txt).

## My mods for Hearth

Everything I've made for Hearth is on Modhold. They all need Hearth Loader.

- [Delve](https://modholdmods.com/g/exanima/mods/3789/delve-a-roguelite-game-mode): endless floors made fresh every run, harder the deeper you go. Begin a Delve from the title menu. (Early access)
- [Combat](https://modholdmods.com/g/exanima/mods/2840/hearth-combat): sliders to tune how hard you hit, how much hits hurt you, and how hard others fight.
- [Controller Support](https://modholdmods.com/g/exanima/mods/2842/controller-support-hearth): play Exanima with a controller, menus and all, with buttons you can change in game.
- [Durability](https://modholdmods.com/g/exanima/mods/2955/durability-hearth): every fight leaves its mark on your gear. Equipment has durability and wear.
- [Enemies](https://modholdmods.com/g/exanima/mods/2883/enemies-hearth): control how many enemies you face, how tough they are, and what they're equipped with.
- [First Person](https://modholdmods.com/g/exanima/mods/2833/hearth-exanima-first-person): play Exanima through your character's own eyes.
- [Item Adder](https://modholdmods.com/g/exanima/mods/2834/hearth-item-adder): pick any item from an in-game menu and add it straight to your inventory.
- [Map System](https://modholdmods.com/g/exanima/mods/2832/hearth-map-system): the game's own paper maps as a mini-map and a full map.
- [Save System](https://modholdmods.com/g/exanima/mods/2838/hearth-save-system): save with a hotkey, auto-save after fights, and keep backups you can restore in game.
- [Skills and XP](https://modholdmods.com/g/exanima/mods/2839/hearth-skills-and-xp-system): finish perks and set your experience rate, through the game's own perk system.
- [Survival](https://modholdmods.com/g/exanima/mods/2841/survival-hearth): a health floor you set yourself and slow passive healing once you're out of danger.
- [Trader](https://modholdmods.com/g/exanima/mods/2953/hearth-trader): adds traders who buy, sell, repair equipment, and heal you.
- [Wanderers](https://modholdmods.com/g/exanima/mods/2895/wanderers-hearth): other living people in the dungeon, companions who'll come with you and invaders who hunt you.

Or see them all on [my Modhold page](https://modholdmods.com/u/ComfyWizard).

## What's new

### 0.9.33

- **Switches slide.** On and off switches glide across now instead of snapping.
- **Settings stay up to date.** If a mod changes one of its own settings while you've got its page open, you see it straight away (with a quick flash) instead of the old value until you reopen the page.
- **Locked settings say why.** Click a greyed-out setting and Hearth tells you why it's locked. Long messages wrap now instead of getting cut off.
- For modders: a switch can lock itself by naming itself in `needs:`, so only your mod can turn it back on, and the new `locked:` tag says why. It's in the guide, next to the other tags.

## Building it yourself

You need MinGW-w64.

Linux: install `mingw-w64` and run `./build.sh`. That's it.

Windows: install MSYS2, open the UCRT64 shell, then run:

```
pacman -S mingw-w64-ucrt-x86_64-gcc
CC=gcc ./build.sh
```

`./build.sh` builds into `build/`, laid out like a player's install. `./build.sh zip` also packs the release zips: the player download, the Nexus one (the same loader without the ModHold link button) and the SDK.

The version number is `HEARTH_VERSION` in `src/core.h`, in case you're wondering why your build still says the old one.

## What's where

| Folder | What's in it |
| --- | --- |
| `src/` | the loader |
| `sdk/` | `hearth_sdk.h` and the modding guide |
| `sdk/example/` | HelloHearth, a tiny example mod |
| `AddressLibrary/` | the game version table and the recipes that find each name |
| `docs/` | the player readme that ships in the zips, and `HOOKS.md` (what the hook manager guarantees) |
| `tests/` | the hook manager's tests, run without the game (`tests/run_hook_tests.sh`) |
| `build.sh` | builds and packs everything |

## Making mods

Start with [sdk/Hearth-Modding-Guide.txt](sdk/Hearth-Modding-Guide.txt). It takes you from an empty folder to a working mod using HelloHearth, which exists purely to be copied and messed with. After that, [sdk/hearth_sdk.h](sdk/hearth_sdk.h) has everything else, including the Address Library (`HearthGetAddressApi`). It's long. Sorry. `Replaces=` is in part 12 of the guide; versions, tags and link buttons are in part 4.

## How it works

This is modeled after a pretty common live memory-patching method (common among the vibe-coded loaders), however, I think there's only one of them that can patch itself after a game update, which this does! I think this is a pretty solid method if you want to avoid editing game files, it just had to be done the right way (and which very few do). Exanima loads `winmm.dll` (wow, classic!) from its own folder without asking any questions, so Hearth brings its own. It passes every call on to the real Windows one, borrows the game's start point for a moment so mods get going before any game code runs, and draws the menu with OpenGL right before each frame hits the screen.

Hooks get checked against the game code first. If two mods go for the same spot, the loader breaks it up before it turns into a brawl.





## Minor issues

Nothing serious that I know of. A few small things worth knowing:

- The game keeps running while the F10 menu or a mod's full-screen view (like a map) is open, so maybe don't open it mid-fight.
- Mods can't be switched on or off mid-game. The switch in F10 -> Mods kicks in the next time you start the game.
- Only Exanima 0.9.5.2 (64-bit) is supported. Another game version needs its own Address Library table before mods will work on it.
- Hearth is still experimental, which is why it isn't 1.0 yet. The way mods talk to it can still change between versions.
- For modders: a few limits just come with hooking a game while it's running. If hooks on one call are added or removed while a thread is inside that call, that one call might run a hook twice or skip it. Hearth can't coordinate with mods that write to the game's memory themselves. And the fast way of pausing the game's threads uses a Windows function that isn't officially documented, with a slower fallback. The details are in [docs/HOOKS.md](docs/HOOKS.md).


## Network disclosure

Hearth itself doesn't connect to the Internet. There's no update checker, and it doesn't send anything anywhere. Mods are separate programs though, so only install mods from people you trust.

## AI disclosure

AI was used to restructure my existing hand-written code so that it would be easier to understand for new modders. AI was used to find bugs throughout the development processes. If you plan to vibe-code a branch of this, please know what you're doing before releasing it. I don't want to include a diatribe about malware but it has to be mentioned. 

## License

MIT, so do what you want with it. If you're able to improve on something though, please contribute. I'd really appreciate it.