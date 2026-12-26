Marvel vs. Capcom 2 (arcade, NAOMI) on the Pandory DX
=====================================================
A matching decompilation of the arcade game, by gibletto:
  https://github.com/gibletto/mvc2-naomi-dc
This is a test build of the port (branch pandorydx of Poligraf/mvc2-naomi-dc).

WHAT YOU ADD
  Your own ROM set, MAME's mvsc2.zip, here:
    <card>/pandory/mvc2/roms/mvsc2/mvsc2.zip
  (make the two folders roms and mvsc2 if they are not there). No ROM is shipped.

FIRST START
  The first start unpacks the ROM set into one 128 MB file, roms/mvsc2/mvsc2.bin,
  beside the zip. It takes a while. Do not switch off. The card needs 150 MB free.

CONTROLS (player 1 / player 2)
  Directions: arrows / PageUp PageDown Home End
  Light punch: E / O       Heavy punch: B / L
  Light kick:  F / P       Heavy kick:  C / M
  Assist 1:    A / K       Assist 2:    D / N      (the columns of the cabinet's Mortal Kombat layout)
  Start: 1 / 2     Coin: 5 / 6 (the launcher starts the game in free play: Start alone is enough)
  Menu: press 1 and 2 together. The game stops. Up and Down move, A (or K) chooses, Left and Right change the volume,
        Start, or 1 and 2 together, closes. In it: Resume, Volume, Arcade settings (difficulty, damage, timer...), Quit.
        Settings are kept with SAVE & EXIT; the game then starts again. Its FREE PLAY line does nothing here: the
        launcher sets free play (MVC2_FREEPLAY below).
  Quit: from the menu, or hold Start and Assist 2 (1 + D for player 1, 2 + N for player 2).

FILES IT CREATES
  mvc2.log (the log), mvc2.cfg (settings), roms/mvsc2/mvsc2.bin (see above), saves.
  An empty file named "nolog" in this folder stops the log.

SWITCHES (set in roms_pandory/scripts/mvc2.sh)
  MVC2_SCALE=fit    on a screen larger than 640x480: as large as fits (integer: whole sizes only; stretch: all of it)
  MVC2_FREEPLAY=0   coins needed        MVC2_STATS=300   frame timing in the log every 300 frames
  MVC2_PIPE=0       draw on the game's thread    MVC2_GL_CPU=n    pin the drawing thread to core n
  MVC2_SHOW=0       make and show the picture on one thread    MVC2_MERGE=0    do not join draws
  MVC2_MARGIN=1500  start each frame this many us before it must (2500): less is quicker buttons
  MVC2_AHEAD=0      do not read the music ahead
  MVC2_CPU0=1       let the threads use CPU 0 too
  MVC2_VBO=0        vertices from memory                       MVC2_GL1="less pool atlas"   sprites on shared pages

SCREENS
  640x480: the picture fills it. 1280x720 and 1024x600: 640x480 in the middle, black around it; MVC2_SCALE=fit makes it
  960x720 on 1280x720 (checked on a PC only, not on the device). Smaller than 640x480 (384x224, 336x240): not supported,
  the picture would have to shrink.

NOT DONE
  The Dreamcast version.

Licence: AGPL-3.0 (LICENSE.txt). Built with Linaro GCC 6.3.1 against SDL 2.0.7.
