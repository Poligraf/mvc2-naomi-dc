#!/bin/bash
# device_test.sh BINARY arcade|dc DATA OUT   the whole game under qemu with a stand-in for the cabinet's button device (gpio-keys, no
# Enter key), Start tapped alone every 4 s from the 8th second, no coin; then hold Start + D, which must end it with code 0.
# TAP=30 (a test of the test: the A key instead of Start) must FAIL.
# DATA: the folder with mvsc2.zip or .bin, or the disc's. OUT: an empty work folder; the log and pictures stay there.
H=$(cd "$(dirname "$0")" && pwd); PDX=${PDX:-/opt/pandorydx}; B=$(realpath "$1"); M=$2; D=$(realpath "$3"); mkdir -p "$4"; cd "$4" || exit 2
"$PDX"/existing_toolchain_gcc_6.3.1_linaro/bin/arm-linux-gnueabihf-gcc -w -shared -fPIC -o shim.so "$H/device_shim.c" || exit 2
cat > keys.py <<'P'
import os, struct, time
f = os.open('/dev/input/event0', os.O_RDWR)
def k(c, v): os.write(f, struct.pack('<iiHHi', 0, 0, 1, c, v) + struct.pack('<iiHHi', 0, 0, 0, 0, 0))
time.sleep(8)
tap = int(os.environ.get('TAP', '2'))       # linux key code: 2 Start
for i in range(8): k(tap, 1); time.sleep(.15); k(tap, 0); print('key', tap, i, flush=True); time.sleep(3.85)
# what the taps alone did, before Start is held to quit: a game counted (arcade), the memory card's file made (Dreamcast)
for n in ('backup.bin', 'vmu_save_A1.bin'):
    if os.path.exists(n): open('before_quit_' + n, 'wb').write(open(n, 'rb').read())
k(2, 1); time.sleep(.5); k(32, 1); time.sleep(3); k(32, 0); k(2, 0); time.sleep(2)
P
export B M D PDX
timeout 90 unshare -rm bash -c 'mount -t tmpfs tmpfs /dev/input && mkfifo /dev/input/event0 || exit 99
python3 -I keys.py > keys.log 2>&1 & 
env HOME=$PWD TMPDIR=$PWD SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=disk SDL_DISKAUDIOFILE=/dev/null QEMU_LD_PREFIX=$PDX/ports/.sysroot \
  MVC2_GL=null MVC2_ROM=$D MVC2_DC_DISC=$D MVC2_FREEPLAY=1 MVC2_STATS=300 MVC2_SHOT=${SHOTS:-600,1200,1800,2400,2700} \
  timeout 55 qemu-arm-static -E LD_LIBRARY_PATH=$PDX/libraries_from_pandoradx -E LD_PRELOAD=$PWD/shim.so "$B" --$M > log 2>&1'
C=$?; I=$(grep -c "input: /dev/input/event0 (gpio-keys), keyboard" log)
if [ $M = dc ]; then [ -s before_quit_vmu_save_A1.bin ]; else [ "$(od -An -tu4 -j12 -N4 before_quit_backup.bin 2>/dev/null | tr -d ' ')" -gt 0 ] 2>/dev/null; fi; T=$?
[ $C = 0 ] && [ "$I" = 1 ] && [ $T = 0 ] && echo "PASS $M: the button device opened, Start alone taken by the game, Start + D quit" ||
    { echo "FAIL $M: exit $C, button device opened $I times, Start taken by the game: $([ $T = 0 ] && echo yes || echo NO)"; exit 1; }
