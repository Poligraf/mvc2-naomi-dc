#!/bin/bash
# cabinet_test.sh           the cabinet's keys, Start, menu and picture place, through the code the cabinet runs: must pass
# cabinet_test.sh mutants   each broken copy must give FAIL lines
H=$(cd "$(dirname "$0")" && pwd); P=$H/../../port; O=$(mktemp -d); bad=0
build() { gcc -std=gnu11 -w -g -fsanitize=address,undefined -DMVC2_PANDORY -DMVC2_MISTER -I"$1/mister" -I"$1/pandory" -I"$1" -I"$P/include" -I"$P/render" -I"$P/sdl" -I"$P/snd" \
    "$H/cabinet_test.c" "$1/pandory/pandory_menu.c" "$P/sdl/menu_font.c" -o "$2" -lm; }
if [ "$1" != mutants ]; then build "$P" "$O/t" && "$O/t"; exit; fi
one() { # name, file, sed
    M=$(mktemp -d "$O/XXXX"); cp -r "$P/mister" "$P/pandory" "$M/"; sed -i "$3" "$M/$2"
    if cmp -s "$M/$2" "$P/$2"; then echo "$1: NOT APPLIED"; return; fi
    build "$M" "$M/t" || { echo "$1: DID NOT COMPILE"; return; }
    timeout 20 "$M/t" > "$M/o" 2>&1; c=$(grep -c ^FAIL: "$M/o")
    [ "$c" -gt 0 ] && echo "$1: caught ($c FAIL lines)" || echo "$1: NOT CAUGHT"
}
while IFS='|' read -r name file cmd; do one "$name" "$file" "$cmd" & done > "$O/all" <<'L'
deaf to the cabinet's buttons|mister/mister_input.c|s/strcmp(name, "gpio-keys") == 0 || (bit(keys, KEY_A) \&\& bit(keys, KEY_1)/(bit(keys, KEY_A) \&\& bit(keys, KEY_ENTER)/
assists swapped|mister/mister_input.c|s/{ KEY_A, 0, JVS_B3 }/{ KEY_A, 0, JVS_B6 }/
N does nothing|mister/mister_input.c|s/{ KEY_N, 1, JVS_B6 },//
Start held back 2 frames|pandory/pandory_start.h|s/START_HOLD = 6/START_HOLD = 2/;s/s->dead\[i\] = 1;/s->dead[i] = 1; s->on[i] = 1;/
a short Start is lost|pandory/pandory_start.h|s/s->least\[i\] = START_LEAST/s->least[i] = 0/
the menu twice for one press|pandory/pandory_start.h|s/s->menu |= !s->latch/s->menu = 1/
1+2 reaches the game|pandory/pandory_start.h|s/s->wait\[i\] = s->on\[i\]/s->on[i]/
held keys press as the menu opens|pandory/pandory_menu.c|s/last = ~0;/last = 0;/
the picture off centre|pandory/pandory_scale.h|s/p.x = (sw - p.w) \/ 2/p.x = 0/
L
wait; cat "$O/all"
! grep -v ": caught" "$O/all" > /dev/null
