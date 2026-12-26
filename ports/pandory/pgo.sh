#!/bin/bash
# The profile-guided build. Two steps, in one build folder (the profile's .gcda lie beside its objects):
#   pgo.sh train BUILD ROMDIR     build it counting, play eight scripted games (different teams and buttons) and the
#                                 attract mode under qemu, no picture drawn
#   pgo.sh use BUILD              build it again from what was counted
# In between, a run on the device adds what qemu cannot (the player, pg_back.c, and the driver's side): run BUILD/mvc2 there with
# GCOV_PREFIX=/tmp/pgo, quit it, bring the files back and merge:  pgo.sh merge BUILD FOLDER
# ROMDIR holds mvsc2.zip or mvsc2.bin (the arcade set's folder). A profile holds counts, nothing of the ROM; it is not committed.
set -e
STEP=$1; B=$(realpath -m "$2"); PDX=${PDX:-/opt/pandorydx}; HERE=$(cd "$(dirname "$0")" && pwd); SRC=$(dirname "$HERE")
[ -n "$2" ] || { sed -n 2,10p "$0"; exit 2; }
build() {
    cmake -S "$SRC" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$HERE/linaro_armhf.cmake" -DPANDORY_SDK="$PDX" -DMVC2_PANDORY_GL=ON \
          -DMVC2_NETPLAY=OFF -DMVC2_OSC=OFF -DCMAKE_BUILD_TYPE=Release -DSDL2_DIR="$HERE/sdl2cfg" -DMVC2_PANDORY_PGO="$1" > /dev/null
    ninja -C "$B" mvc2 > "$B/pgo-$1.log" 2>&1 || { tail -30 "$B/pgo-$1.log"; exit 1; }
}
# game n: a press every 8 to 30 frames; the picks first, moving about the globe
presses() {
    awk -v n="$1" 'BEGIN { srand(n * 7919); split("left right up down", d, " "); printf "1200:start";
        for (f = 1330; f < 2500; f += 30) printf ",%d:%s", f, int((f - 1330) / 30) % 3 == 2 ? "b" (1 + int(rand() * 2)) : d[1 + int(rand() * 4)];
        for (; f < 9000; f += 8 + int(rand() * 22)) { r = rand();
            printf ",%d:%s", f, r < 0.4 ? d[1 + int(rand() * 4)] : "b" (1 + int(rand() * 6));
            if (rand() < 0.3) printf ",%d:%s", f + 1, "b" (1 + int(rand() * 6));
            if (rand() < 0.02) printf ",%d:start", f } }'
}
play() {
    W=$(mktemp -d); ln -s "$ROM" "$W/rom"
    (cd "$W" && env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=/dev/null QEMU_LD_PREFIX="$PDX/ports/.sysroot" \
        LD_LIBRARY_PATH="$PDX/libraries_from_pandoradx" MVC2_GL=null MVC2_ROM="$W/rom" MVC2_FRAMES=9000 MVC2_FPS=0 MVC2_FREEPLAY=1 \
        MVC2_SOUND=1 MVC2_AUDIO=0 MVC2_PRESS="$2" timeout 900 qemu-arm-static "$B/mvc2" --arcade > "$B/train-$1.log" 2>&1) \
        && echo "game $1: done" || echo "game $1: FAILED, $B/train-$1.log"
    rm -f "$W"/*.bin "$W/rom"; rm -rf "$W"
}
case $STEP in
train)
    ROM=$(realpath "$3"); [ -d "$ROM" ] || { echo "no ROM folder"; exit 2; }
    build generate
    find "$B" -name '*.gcda' -delete
    for n in 1 2 3 4 5 6 7 8; do play $n "$(presses $n)" & done; play attract "" & wait
    echo "$(find "$B" -name '*.gcda' | wc -l) of $(find "$B" -name '*.o' | wc -l) files counted" ;;
merge)
    T=$PDX/existing_toolchain_gcc_6.3.1_linaro/bin/arm-linux-gnueabihf-gcov-tool; M=$(mktemp -d)
    F=$(realpath "$3")$B; [ -d "$F" ] || { echo "$F: none there"; exit 2; }
    "$T" merge -o "$M" "$F" "$B" 2>&1 | tail -3
    n=$(find "$M" -name '*.gcda' | wc -l); [ "$n" -gt 0 ] && cp -r "$M/." "$B/"; rm -rf "$M"; echo "$n files merged" ;;
use) build use; echo "built: $B/mvc2" ;;
esac
