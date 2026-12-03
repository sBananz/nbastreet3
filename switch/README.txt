NBA Street V3 for Nintendo Switch (STREETV3NX)
==============================================

A native Switch port of NBA Street V3 (NTSC Xbox version), built from a
static recompilation of the game. It runs as homebrew (.nro): widescreen,
Switch controls and button prompts.

This package does NOT contain the game's data. You need your own copy
of the NTSC (North American) Xbox disc.


WHAT YOU NEED
-------------
- A Switch running custom firmware (Atmosphere) with the Homebrew Menu.
- Your own dump of the NTSC Xbox NBA Street V3 disc: default.xbe and the
  folders next to it (cscripts, database, fe, music, sfx, speech, videos,
  xf).
- About 7.5 GB free on the SD card: ~2.1 GB for the game files, plus ~5.2 GB
  of emulated Xbox hard disk that the game creates the first time it starts.


INSTALLING
----------
1. Copy the "streetv3nx" folder to sdmc:/switch/ on your SD card.
   You should end up with:

     sdmc:/switch/streetv3nx/STREETV3NX.nro
     sdmc:/switch/streetv3nx/STREETV3NX.sym
     sdmc:/switch/streetv3nx/NBA Street V3 env.txt
     sdmc:/switch/streetv3nx/README.txt

2. Copy your disc dump into a "game" folder next to it:

     sdmc:/switch/streetv3nx/game/default.xbe
     sdmc:/switch/streetv3nx/game/fe/...
     sdmc:/switch/streetv3nx/game/xf/...       (and the other folders)

3. Start the Homebrew Menu by opening a game while holding R
   (title override). Don't use the Album: homebrew started from there
   doesn't get enough memory to run the game.

4. Pick NBA Street V3 (STREETV3NX). The first start takes a few minutes
   longer while the emulated hard disk (Partition0-5.img) is created.


CONTROLS
--------
In a match (Xbox layout by button position):

  A               shoot / dunk
  B               pass
  X               random trick move
  Right stick     trick stick
  L R ZL ZR       turbo (any two together: the Xbox Black + White)
  +               pause

Menus: A confirm, B back. Every control setting is in section 1 of
"NBA Street V3 env.txt".

There is no Xbox Live: the main menu's Online entry is greyed out.


SAVES
-----
Your saves are in sdmc:/switch/streetv3nx/game/UDATA/45410058/. Don't delete
that folder, or the Partition*.img files. To update, replace only
STREETV3NX.nro (and STREETV3NX.sym).


IF SOMETHING GOES WRONG
-----------------------
Set RECOMP_LOG_LEVEL=info in "NBA Street V3 env.txt", make it happen again,
and open an issue at https://github.com/sBananz/nbastreet3/issues with
STREETV3NX.log (and crash_report.log if there is one).

The build contains code translated from your copy of the game: keep it to
yourself.

Unofficial fan project, not affiliated with EA, the NBA, Microsoft or
Nintendo. GPL-3.0-only.
