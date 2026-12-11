HEARTH LOADER 0.9.31
by ColtonDev. Open source, MIT license.

A mod loader for Exanima 0.9.5.2 (64-bit). It loads your mods when the game
starts and gives them a settings menu inside the game.

Heads up: Hearth is still experimental, which is why it isn't at 1.0 yet.
Things can change or break between versions, including how mods talk to the
loader. A full 1.0 release is coming once it's feature complete.

INSTALL
Put these in your Exanima folder (the one with Exanima.exe):

  winmm.dll                      starts the loader with the game
  HearthLoader\HearthCore.dll    the loader itself
  HearthLoader\AddressLibrary\   where everything lives in your game version

Updating? Unzip the new one over the old one and say yes to replacing files.
Your mods and their settings stay put.

Start the game and press F10. If the menu shows up, you're good.

Mods go in HearthLoader\Mods. Each mod is a .dll plus a small .hearth.ini file
that tells the loader about it. Their settings get saved in
HearthLoader\Config\<mod id>. If you want either folder somewhere else, you
can change that in HearthLoader\HearthLoader.ini.

THE F10 MENU
F10 opens the menu right inside the game. Every mod gets its own tab with its
switches, sliders and choices. Pick a setting and you'll see a short
explanation of what it does.

Changes save as soon as you make them, so there's no Save button to forget.
Defaults puts a page back how it came. Esc, F10 or Close gets you out.

A few other things worth knowing:
- The game keeps running while the menu is open. Maybe don't open it
  mid-fight.
- In first person, press Alt to free the mouse.
- Long pages scroll. The tabs and the Mods list are in name order.
- Some mods keep their settings in their own file. Those get an
  "Open settings file" button.
- If the menu can't start for some reason, F10 opens a plain settings window
  instead. The log will say what went wrong.
- Don't like F10? Change it on the Controls page, or in HearthLoader.ini
  under [UI] SettingsKey=F10.

CONTROLLER
With the Controller mod you can use the menu without touching the mouse. A
highlight moves through the tabs and settings. (Modders: you can drive it
yourself with HearthMenuNav, see SDK\hearth_sdk.h.)

KEYS
The Controls page lists every mod's keys, plus the menu key. Click one, press
the new key (Ctrl, Shift and Alt combos work) and it's saved straight away.
Esc cancels, Backspace clears it. If that key was already taken by something
else, that one loses it and the menu tells you which, so nothing ends up on
the same key twice.

MESSAGES
Mods can pop up short messages at the top of the screen, like when a save
worked or an item was given. They're quiet: Hearth never plays a sound for
them. The "Hearth Loader" page in F10 can turn messages off, and set how long
they stay up.

FONT
The menu and messages use Exanima's own lettering, read straight from the
game's font file (nothing gets copied or installed). If it's hard to read, use
the "Game font" option on the "Hearth Loader" page to switch to a plain
Windows font.

TURNING MODS OFF
No need to delete anything. F10 -> Mods has an on/off switch for every mod.
Mods can't start or stop mid-game, so the switch kicks in the next time you
start the game (the list says "Off after restart" until then). The mod's
settings are kept.

The switches are saved in HearthLoader.ini as
[Loader] DisabledMods=ModId1,ModId2 if you'd rather edit it by hand.

HEARTH ADDRESS LIBRARY
Inspired by Skyrim's Address Library. Mods ask Hearth for the game things they
need by name, and Hearth looks them up in a table for your game version
(HearthLoader\AddressLibrary). After a game update only that table needs
redoing, not every mod. If a mod needs something the table doesn't have, that
mod stays off and the log says which name, instead of crashing your game.
The log also says which game version Hearth found.

CONTENT PACKS
New and replaced game content, without touching any of the game's files. Each
pack is a folder in HearthLoader\Content. When the game reads one of its
packages, Hearth adds the pack's entries (or swaps in the pack's copy of one
the game already has). A pack's Items.txt adds new items, each a copy of a
game item with its own name and stats (Item Adder makes these for you). Items
keep the same id every time you play, so saves stay safe. If you remove a
pack, its items are kept as plain copies so saves with them still load.

MODS THAT CARRY OTHER MODS
A mod can have other mods built into it (the Delve does). While it's on,
Hearth doesn't start the separate copies: F10 -> Mods shows them as
"Off - built into <mod>", and a message on screen tells you which and why.
Your own on/off choices are kept, and they start again if you switch the
bigger mod off.

LOGS
HearthLoader\Logs, newest 10 kept. If something breaks, look here first.
Set [Loader] Console=1 in HearthLoader.ini for a live console window.

MAKING MODS
The modding kit is in the SDK download (HearthLoader-SDK-<version>.zip), and
in the repo:
  Codeberg: https://codeberg.org/ColtonDev/Hearth_Loader
  GitHub:   https://github.com/cmfyanon12/Hearth_Loader

Start with SDK\Hearth-Modding-Guide.txt. It goes step by step from nothing to
a working mod, using the little example in SDK\Example (made to be copied and
messed with). Everything else is in SDK\hearth_sdk.h.

The loader checks every hook against the game code, refuses clashes between
mods, and keeps track of every hook so it can be undone.

HOW IT WORKS
Exanima loads winmm.dll from its own folder, so Hearth brings its own. It
passes every call on to the real Windows winmm.dll, and briefly takes over the
game's entry point so mods start on the main thread before any game code runs.

The menu is drawn with OpenGL just before each frame is shown. Hearth takes
over the game's pointer to wglSwapBuffers, draws, then calls the original.
While the menu is open it takes the game window's mouse and keyboard input,
and holds back SetCursorPos/ClipCursor (from the game and from mods) so the
mouse can move freely. The game doesn't see your mouse clicks while the menu
or a mod's full-screen view (like a map) is open, so you won't swing your
weapon by accident.

NETWORK DISCLOSURE
Hearth itself doesn't connect to the Internet. There's no update checker, and
it doesn't send anything anywhere. Mods are separate programs though, so only
install mods from people you trust.

AI DISCLOSURE
AI was used to restructure my existing hand-written code so that it would be
easier to understand for new modders. AI was used to find bugs throughout the
development processes.

SOURCE
The full source is on Codeberg and GitHub (links above), and in
HearthLoader\Source in the SDK download. Build it with MinGW-w64 (see
build.sh).

CHANGES
0.9.31
- No more chimes. Messages from mods (and from Hearth itself) don't make a
  sound anymore, ever, so the Sounds switch is gone from the "Hearth Loader"
  page. The messages still show, same as before. The game's own sounds aren't
  touched.
- Under the hood: when a mod changes the game while it's running, Hearth now
  makes sure no part of the game can trip over a half-made change, and checks
  every change it makes. Nothing you'll see, just fewer ways for things to go
  wrong. (Modders: see HOOKS.md in the SDK download.)
- For modders: a screen can now be one the player has to answer - no close
  cross, and Esc and F10 don't close it - and it can leave out its frame and
  background. See the modding guide.
- For modders: a new code patch service, for when a mod needs to change a few
  bytes of the game's code rather than a call or a pointer. Hearth checks and
  keeps track of those too, so no mod has to patch the game by itself anymore
  (the Delve and Hearth Trader don't, from this version on). And there's room
  for 4096 hooks now instead of 128.

0.9.30
- Smoother big screens. Hearth used to send a mod's whole picture to your
  graphics card every single frame, even when nothing on it had changed. Now
  it only does that when something actually changed, so things like Map
  System's full map run a lot smoother. (Modders: see the canvas's new serial
  number in SDK\hearth_sdk.h. Don't use it and nothing changes for you.)

0.9.29
- Mod screens can have their own look. They don't have to cover the whole
  game anymore: a mod can make its screen smaller, let you see the game
  through it, fade it in and out, or drop the title bar. The Delve's prayer
  screen is the first one to use it.

0.9.28
- The Hearth Address Library. Mods ask Hearth for things in the game by name
  instead of carrying fixed addresses, so after a game update I fix one table
  instead of every mod. If a mod asks for something that isn't there, it sits
  that one out and the log says why, instead of crashing your game.
- Content packs. Folders in HearthLoader\Content can add new items (or swap
  out game content) without touching any of the game's files.
- Mods that carry other mods. If a mod has another one built in, Hearth won't
  start a second copy of it.
- No more accidental swings: clicking around in the F10 menu or a mod's full
  screen (like a map) doesn't reach the game anymore.

LICENSE
MIT, so do what you want with it. If you're able to improve on something
though, please contribute. I'd really appreciate it.
