# Building the Pandory DX port

Needs the toolchain checkout (`Poligraf/pandorydx-toolchain`) at `/opt/pandorydx`, CMake, Ninja and zip. No ROM is needed to build.

```sh
cmake -S ports -B build-gl -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$PWD/ports/pandory/linaro_armhf.cmake \
      -DMVC2_PANDORY_GL=ON -DMVC2_SDL3=OFF -DMVC2_NETPLAY=OFF -DMVC2_OSC=OFF -DSDL2_DIR=$PWD/ports/pandory/sdl2cfg
cmake --build build-gl --target mvc2
sh ports/pandory/package.sh build-gl dist        # dist/mvc2.zip, unpacked onto the root of the card
```

`package.sh` makes the Dreamcast version's launcher (`mvc2_dc.sh`) from `launcher/mvc2.sh`; one binary plays both.

The released build is also optimised with a profile, which is recorded from a run with your own ROM: `ports/pandory/pgo.sh`.

What is where: `ports/port/pandory/` has the picture (`pandory_gl.c`, `pg_front.c`, `pg_back.c`, `pandory_scale.h`), the sound, the ROM
read-ahead and the menu (`pandory_menu.c`, `pandory_start.h`); the keys are in `ports/port/mister/mister_input.c`. `README.txt` here is
the player's.

Tests, on a PC:

| | |
|---|---|
| `tests/cabinet_test.sh`, `tests/cabinet_test.sh mutants` | every cabinet key as key events, Start, 1+2, the menu, the picture's place |
| `tests/device_test.sh BINARY arcade\|dc DATA OUT` | the whole game under qemu with a stand-in for the cabinet's button device: opened, Start alone taken by the game, Start + D quits |
| `tests/pgreplay/` (its README.txt) | the picture, the screen sizes and the threads; needs files made from your ROM |
| `MVC2_KEYS=n:code:down,...` | keys for the game itself under qemu, at the nth read of the input |
