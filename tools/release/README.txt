FEAR Splitscreen 0.1.1 (preview)
================================

Play the F.E.A.R. campaign together on one PC: two players, two controllers, one screen split in two.
You only need one copy of the game.

Sections: What you need - Install - Playing - Controls - How co-op works - Settings - Updating -
Uninstall - Troubleshooting - Known issues

Unofficial, non-commercial fan mod, made with the F.E.A.R. Public Tools and distributed as a mod as
their documentation describes. Contains no retail game content. Requires your own copy of F.E.A.R.
Not endorsed by Monolith or Warner Bros.


WHAT YOU NEED
-------------
- F.E.A.R. Ultimate Shooter Edition from Steam, kept up to date by Steam (version 1.08).
  The expansions (Extraction Point, Perseus Mandate) are not supported yet.
- Steam, running while you play.
- Two Xbox-compatible controllers (Xbox One / Series pads, or any pad that works as an Xbox pad).
  A wired connection or the Xbox wireless adapter works best; some Bluetooth pads lag or drop out.
- Windows 10 or 11 (tested on Windows 11).


INSTALL (takes about a minute)
------------------------------
There's no installer: you just copy the mod into your game folder.

1. Find your game folder: in Steam, right-click F.E.A.R. > Manage > Browse local files.
   A window opens on the "FEAR Ultimate Shooter Edition" folder (the one with FEAR.exe in it).
2. Open the downloaded zip and drag everything inside it into that folder:
     SplitScreen                      (a folder: the mod itself)
     Play FEAR Splitscreen.bat        (starts the game with the mod)
     FEAR Splitscreen README.txt      (this file)
   Or right-click the zip > "Extract All...", and pick the game folder as the destination.
3. Optional but handy: right-click "Play FEAR Splitscreen.bat" > Send to > Desktop (create shortcut).
   (On Windows 11 you may need "Show more options" first.)

That's it. Nothing in the game is changed or replaced, and your normal game and its saves in Steam
stay exactly as they were. The first time you start the mod, "Play FEAR Splitscreen.bat" also adds
two small files to the game folder:
  SplitScreen.archcfg    the game's own Default.archcfg plus one line: SplitScreen
  steam_appid.txt        contains 21090, F.E.A.R.'s Steam ID, so the game starts without Steam's Play button
Splitscreen saves and settings go to Documents\FEAR-Splitscreen, separate from your normal ones.

"Play FEAR Splitscreen.bat" is a plain text file: right-click > Edit (or open it in Notepad) to
read every line. If Windows shows "Windows protected your PC" the first time, click "More info",
then "Run anyway". Windows says this about any file downloaded from the internet.

Used the 0.1.0 version with Install.cmd? Just copy the new files over it (say yes to replace). Your
desktop shortcut and your saves keep working.


PLAYING
-------
1. Start Steam.
2. Plug in (or turn on) both controllers. The first one Windows sees is player 1, the second is
   player 2.
3. Double-click "Play FEAR Splitscreen.bat" (or the shortcut you made to it). Not "Play" in Steam:
   that starts the normal game.
4. Start a new game or load a splitscreen save. Player 2 joins automatically.


CONTROLS
--------
Both players use the same Xbox controller layout:

  Left stick ............ move (push it all the way to run, lightly to walk)
  Right stick ........... look around
  Click left stick ...... lean (hold it in and tilt the left stick left or right)
  Click right stick ..... melee attack

  Right trigger (RT) .... fire
  Left trigger (LT) ..... aim / zoom
  Right bumper (RB) ..... slow-mo
  Left bumper (LB) ...... throw grenade

  A ..................... jump
  B ..................... crouch
  X ..................... use / pick up / reload
                          (next to a downed partner: hold X to revive them)
  Y ..................... next weapon
  Hold Y ................ drop the gun you're holding (hold for half a second)

  D-pad up .............. flashlight
  D-pad down ............ use a medkit
  D-pad left / right .... lean left / right

  Back .................. next grenade type
  Start ................. pause menu

  Player 2 only:
  Hold Back ............. jump to player 1's side (if you get stuck or lost)

In menus, player 1's controller works too: left stick or D-pad to move, A to select, B to go back.
Keyboard and mouse still work for player 1, as in the normal game.


HOW CO-OP WORKS
---------------
- Each player has their own health, armor, guns, ammo, medkits, flashlight and slow-mo meter.
  Either player can start slow-mo, and it slows the game for both.
- Whoever picks an item up first gets it. Player 2 starts each level with a copy of player 1's gear.
- If a player goes down, the other can revive them: stand next to them and hold X for 4 seconds.
  If nobody does within 30 seconds, they get back up next to their partner by themselves.
  If both players are down at the same time, it's game over and you go back to the last save, as in
  the normal game.
- Cutscenes, rides and level changes follow player 1; player 2 is brought along automatically.
- Saving and loading work as normal and keep player 2's health, armor and gear.


SETTINGS
--------
Change these from the pause menu or main menu under Options:
- Options > Display > Splitscreen: "Top / bottom" (default) or "Side by side".
- Options > Display > Subtitle size: "Normal" (the game's original, small), "Large" (default,
  readable from a couch) or "Extra large". Subtitles appear in player 1's half of the screen.
- To see subtitles at all, they must also be turned on: Options > Game > Subtitles.
- Options > Display > V Sync: turn this ON if you have a high refresh-rate monitor (120 Hz or more).
  Without it the game runs at hundreds of frames per second, and F.E.A.R.'s physics act up at very
  high frame rates.

Extras: make a desktop shortcut to "Play FEAR Splitscreen.bat" (see Install, step 3), right-click
the shortcut > Properties, and add these to the END of the "Target" box, after a space:
  +SplitPad1 1 +SplitPad2 0    swap which controller is player 1 and which is player 2
  +SplitBorderless 0           play in a normal window instead of a borderless full-screen one


UPDATING TO A NEW VERSION
-------------------------
Close the game and copy the new zip's files into the game folder, replacing the old ones. Your
splitscreen saves are kept and still load.


UNINSTALL
---------
Delete these from your game folder:
  SplitScreen  (the folder)
  SplitScreen.archcfg
  Play FEAR Splitscreen.bat
  FEAR Splitscreen README.txt
  steam_appid.txt   (only if it wasn't there before; it does no harm if you leave it)
and the desktop shortcut if you made one. Your splitscreen saves are in Documents\FEAR-Splitscreen;
delete that folder too if you don't want them. Your normal game is untouched either way.


TROUBLESHOOTING
---------------
"This file has to be in your F.E.A.R. folder, next to FEAR.exe."
    The files went somewhere else. Copy them into the folder Steam opens with Manage > Browse local
    files (Install, step 1).
"The SplitScreen folder is missing."
    Only the .bat was copied. Copy the SplitScreen folder from the zip into the game folder too.
The game doesn't start, or starts without splitscreen
    Check that your game is the current Steam version: in Steam, right-click F.E.A.R. > Properties
    > Installed Files > Verify integrity of game files. Then start it again with the .bat.
Nothing happens, or Steam opens the normal game
    Make sure Steam is running and signed in, then try again.
Player 2 doesn't move / the controllers are swapped
    Make sure both controllers are connected before starting the game. To swap them, see
    "Extras" above.
One controller lags or stops responding
    This is usually Bluetooth. Try a cable or an Xbox wireless adapter.
No subtitles
    Turn them on in Options > Game > Subtitles.


KNOWN ISSUES IN THIS PREVIEW
----------------------------
- Two ladders in the Wades level (in the shaft and by the lower area) can drop player 2 below the
  ladder after climbing down. Step off carefully, or hold Back to rejoin player 1.
- Full-screen effects (slow-mo, damage) are centred on the whole screen rather than on each player's
  half, and dim player 2's HUD a little.
- Climbing onto a ladder from the top has no "get on" animation for player 2.
- Tested on Windows 11 with NVIDIA graphics. Other setups, controller brands and multiple monitors
  haven't been tested yet.
