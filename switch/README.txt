STREETV3NX -- NBA Street V3 (Xbox, NTSC) for Nintendo Switch
=============================================================

BRING-UP BUILD. It boots to the EA splash on a Switch; expect it to stop
early. What it writes to STREETV3NX.log is what moves the port forward.

SD card layout (everything in one folder):

  sdmc:/switch/streetv3nx/
      STREETV3NX.nro           the game
      STREETV3NX.sym           symbol map (crash addresses; keep it beside the .nro)
      NBA Street V3 env.txt    settings (bring-up copy, see its header)
      game/                    YOUR OWN NTSC disc rip: default.xbe + cscripts/,
                               database/, fe/, music/, sfx/, speech/, videos/, xf/
      STREETV3NX.log           written at every start (the previous one is kept
                               as STREETV3NX.prev.log)

The first start creates the emulated Xbox hard-disk images (Partition0-5.img)
in the same folder. Start it from the Homebrew Menu opened over a game (hold R
while starting a game), not from the Album: applet mode has too little memory.

There is no Xbox Live: the game sees no network cable and should play offline.

After a run, send STREETV3NX.log (and crash_report.log if there is one).

The build contains code translated from your copy of the game: keep it to
yourself.
