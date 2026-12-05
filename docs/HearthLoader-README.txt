HEARTH LOADER 0.9.11 by ColtonDev - open source (MIT License)
An open-source mod loader for Exanima 0.9.5.2 x64.

INSTALL
Put these in the Exanima folder (the one with Exanima.exe):
  winmm.dll                          <- starts the loader with the game
  HearthLoader\HearthCore.dll        <- the loader
Mods go in HearthLoader\Mods: each mod's .dll plus its manifest
(MyMod.hearth.ini). Their settings are kept in HearthLoader\Config\<mod id>.
Both folders can be changed in HearthLoader\HearthLoader.ini.

USING IT
- F10 in game opens the mod settings menu, drawn inside the game: a tab for
  every mod with switches, sliders and named choices, and help for the
  selected setting. Changes save by themselves as you make them; Defaults puts
  a page back as it came. Esc, F10 or Close closes it. Mods that keep their
  settings in their own file get an "Open settings file" button. The game
  keeps running while the menu is open. In first person, press Alt to free the
  mouse. Long lists and pages scroll. Mods' tabs, and the Mods list, are
  in name order.
- With a controller (and the Controller mod), the menu can be used without
  the mouse: a highlight moves through the tabs and settings.
  Mods can drive it with HearthMenuNav (see SDK\hearth_sdk.h).
- Messages: mods show short messages at the top of the screen (a save worked,
  an item was given, a perk finished...) with a chime or warning sound. The
  "Hearth Loader" page in F10 turns sounds and messages on or off and sets
  how long messages stay up.
- The menu and messages use Exanima's own lettering, read from the game's
  font file (nothing is copied or installed). "Game font" on the "Hearth
  Loader" page switches to a plain Windows font if you find it easier to read.
- Controls (in the F10 menu) lists every mod's keys and the menu's own key.
  Click a key and press the new one (Ctrl/Shift/Alt allowed); it is saved at
  once. Esc cancels, Backspace clears. If the key was used by something else,
  that one is left with no key and the menu tells you which.
- If the in-game menu can't start (the log says why), F10 opens a plain
  settings window instead.
- The menu key is also in HearthLoader\HearthLoader.ini, [UI] SettingsKey=F10.
- Turn a mod off without removing it: F10 -> Mods has an on/off switch for
  every mod. Mods can't start or stop mid-game, so a switch applies the next
  time you start the game (the list shows "Off after restart" until then);
  the mod's settings are kept. The switches are saved in HearthLoader.ini,
  [Loader] DisabledMods=ModId1,ModId2, which you can also edit by hand.
- Logs: HearthLoader\Logs (newest 10 kept). [Loader] Console=1 shows a live
  console window.

MAKING MODS
The modding kit is in the SDK download (HearthLoader-SDK-<version>.zip) and on
Codeberg: https://codeberg.org/ColtonDev/Hearth_Loader
It has a step-by-step guide (SDK\Hearth-Modding-Guide.txt), a small example
mod to try and change (SDK\Example), and the full reference (SDK\hearth_sdk.h).
The loader checks every hook against the game code, refuses clashes between
mods and records them so they can be undone.

HOW IT WORKS
Exanima loads winmm.dll from its own folder. Hearth's winmm.dll passes every
call on to the real Windows winmm.dll, and briefly takes over the game's entry
point so mods start on the main thread before any game code runs.
The menu is drawn with OpenGL just before each frame is shown: Hearth takes
over the game's pointer to wglSwapBuffers, draws, then calls the original.
While the menu is open it takes the game window's mouse and keyboard input,
and holds back the game's (and mods') SetCursorPos/ClipCursor so the mouse
moves freely.

SOURCE
The full source is on Codeberg (link above), and in HearthLoader\Source in
the SDK download. Build with MinGW-w64 (see build.sh).
