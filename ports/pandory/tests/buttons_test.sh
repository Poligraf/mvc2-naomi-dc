#!/bin/sh
# Host-native button test (playbook 8.7): every cabinet button through the game's input path (input_sdl.c).
#   sh buttons_test.sh            the test must pass
#   sh buttons_test.sh mutants    each mutant (a wrong key) must FAIL
set -e
HERE=$(cd "$(dirname "$0")" && pwd); P=$HERE/../../port
OUT=${TMPDIR:-/tmp}/mvc2_buttons_test; mkdir -p "$OUT"
build() {   # $1 = source dir to take input_sdl.c / pandory_keys.h from, $2 = binary
    cc -std=gnu11 -w -DPK_TEST -DMVC2_PANDORY -DMVC2_SDL2_OLD -I"$1" -I"$P/sdl" -I"$P/include" $(sdl2-config --cflags) \
        "$HERE/buttons_test.c" -o "$2" $(sdl2-config --libs) $EXTRA
}
run() { SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy "$1"; }
if [ "$1" = mutants ]; then
    n=0; bad=0
    while IFS='|' read -r name from to; do
        n=$((n+1)); M=$OUT/m$n; rm -rf "$M"; mkdir -p "$M"; cp "$P/sdl/"*.h "$P/sdl/input_sdl.c" "$M/"
        sed -i "$from" "$M/pandory_keys.h"
        if ! grep -q . "$M/pandory_keys.h" || cmp -s "$M/pandory_keys.h" "$P/sdl/pandory_keys.h"; then echo "mutant $name: NOT APPLIED"; bad=1; continue; fi
        (cd "$M" && cc -std=gnu11 -w -DPK_TEST -DMVC2_PANDORY -DMVC2_SDL2_OLD -I"$M" -I"$P/include" $(sdl2-config --cflags) \
            "$HERE/buttons_test.c" -o "$M/t" $(sdl2-config --libs)) 2>&1 | tail -3
        if [ ! -x "$M/t" ]; then echo "mutant $name: DID NOT COMPILE (proves nothing)"; bad=1; continue; fi
        if run "$M/t" >"$M/out.txt" 2>&1; then echo "mutant $name: PASSED (the test cannot fail!)"; bad=1
        elif [ "$(grep -c FAIL "$M/out.txt")" -gt 0 ]; then echo "mutant $name: failed as it must ($(grep -c FAIL "$M/out.txt") FAIL lines)"
        else echo "mutant $name: crashed without a FAIL line (proves nothing)"; bad=1; fi
    done <<'LIST'
B and E swapped (heavy and light punch)|s/PK_E, PK_B, PK_A, PK_F, PK_C, PK_D, PK_1, PK_5 }/PK_B, PK_E, PK_A, PK_F, PK_C, PK_D, PK_1, PK_5 }/|
A and D swapped (the assists)|s/PK_B, PK_A, PK_F, PK_C, PK_D, PK_1, PK_5 }/PK_B, PK_D, PK_F, PK_C, PK_A, PK_1, PK_5 }/|
D unmapped|s/PK_C, PK_D, PK_1, PK_5 }/PK_C, 0, PK_1, PK_5 }/|
P2 kick keys swapped|s/PK_P, PK_M, PK_N, PK_2/PK_M, PK_P, PK_N, PK_2/|
quit needs no Start|s/(scancode == PK_D \&\& s->held\[0\])/(scancode == PK_D)/|
chord fires twice|s/ \&\& !s->latch) {/) {/|
LIST
    exit $bad
fi
build "$P/sdl" "$OUT/t"
run "$OUT/t"
