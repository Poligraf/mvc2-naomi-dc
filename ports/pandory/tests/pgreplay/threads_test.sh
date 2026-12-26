#!/bin/bash
# threads_test.sh lists...   (files MVC2_LISTS wrote: made from the ROM, never committed)
# pandory_gl.c's threads on a PC: ThreadSanitizer, one result whatever the threads, slow and starved threads, starts and
# stops, and two broken copies that must fail. Everything runs at once; about a minute. OUT=folder for what it builds.
H=$(cd "$(dirname "$0")" && pwd); P=$H/../../../port; O=${OUT:-$(mktemp -d)}; L=$1; mkdir -p "$O"; bad=0
INC="-I$H -I$P -I$P/include -I$P/render -I$P/sdl -I$P/mister -I$P/pandory $(sdl2-config --cflags)"
build() { # name, pandory_gl.c, flags
    gcc -std=gnu11 -g -w -DPG_TEST -DMVC2_MISTER -DMVC2_PANDORY -DMVC2_PANDORY_GL $3 $INC "$H/threads.c" "$2" "$P/pandory/pg_front.c" "$P/pandory/pg_back.c" \
        "$P/render/rd.c" "$P/render/rd_gl1.c" "$P/render/rd_gl1_tex.c" -o "$O/$1" $(sdl2-config --libs) -lm -lpthread || exit 2; }
# the mutants: a slot is recorded into while it is played; the game's frame is taken without waiting for the drawing
sed 's/while (playing == making || queued == making)/while (0)/' "$P/pandory/pandory_gl.c" > "$P/pandory/mut1.c"
python3 - "$P/pandory" <<'PY'
import sys
s=open(sys.argv[1]+'/pandory_gl.c').read(); i=s.index('void mister_gl_hand'); j=s.index('while (has_work || reading)',i)
open(sys.argv[1]+'/mut2.c','w').write(s[:j]+'while (has_work)'+s[j+len('while (has_work || reading)'):])
PY
cmp -s "$P/pandory/pandory_gl.c" "$P/pandory/mut1.c" && { echo "FAIL mutant 1 changed nothing"; bad=1; }
build tsan "$P/pandory/pandory_gl.c" "-O1 -fsanitize=thread" & build asan "$P/pandory/pandory_gl.c" "-O1 -fsanitize=address,undefined -fno-sanitize=alignment" &
build fast "$P/pandory/pandory_gl.c" -O2 & build m1 "$P/pandory/mut1.c" "-O1 -fsanitize=thread" & build m2 "$P/pandory/mut2.c" "-O1 -fsanitize=thread" & wait
rm -f "$P/pandory/mut1.c" "$P/pandory/mut2.c"
export ASAN_OPTIONS=detect_leaks=0 TSAN_OPTIONS=halt_on_error=0 LC_ALL=C; cd "$O"
( MVC2_PIPE=0 MVC2_SHOW=0 ./fast "$L" 300 ) > ref; ( MVC2_PIPE=0 MVC2_SHOW=0 ./fast "$L" 40 ) > ref40
( timeout 100 ./tsan "$L" 60 > o.tsan 2>&1; echo $? > r.tsan ) &
( SLOW_PLAY=9000 timeout 100 ./tsan "$L" 60 > o.tsan2 2>&1; echo $? > r.tsan2 ) &
( timeout 100 ./asan "$L" 60 > o.asan 2>&1; echo $? > r.asan ) &
( for i in $(seq 20); do timeout 20 ./fast "$L" 300 || echo "exit $?"; done > o.same ) &
( MVC2_PIPE=1 MVC2_SHOW=0 timeout 60 ./fast "$L" 300; MVC2_PIPE=0 MVC2_SHOW=1 timeout 60 ./fast "$L" 300 ) > o.modes &
( SLOW_PLAY=20000 timeout 60 ./fast "$L" 300; SLOW_GAME=20000 timeout 60 ./fast "$L" 300 ) > o.slow &
( taskset -c 0 timeout 60 ./fast "$L" 300; SLOW_PLAY=3000 taskset -c 0 timeout 60 ./fast "$L" 300 ) > o.one &
( for i in $(seq 50); do timeout 20 ./fast "$L" $((i % 4)) > /dev/null || echo "exit $?"; done > o.quit ) &
( SLOW_PLAY=9000 timeout 100 ./m1 "$L" 40 > o.m1 2>&1 ) & ( timeout 100 ./m2 "$L" 40 > o.m2 2>&1 ) & wait
say() { if [ "$2" = 1 ]; then echo "ok   $1"; else echo "FAIL $1"; bad=1; fi; }
same() { [ "$(sort -u "$1")" = "$(cat ref)" ] && [ "$(wc -l < "$1")" = "$2" ] && echo 1; }
MVC2_PIPE=0 MVC2_SHOW=0 ./fast "$L" 60 > ref60
for t in tsan tsan2 asan; do
    n=$(grep -c "WARNING: ThreadSanitizer\|ERROR: AddressSanitizer\|runtime error" o.$t)
    say "$t: $n reports, exit $(cat r.$t), the same result" "$([ "$n" = 0 ] && [ "$(cat r.$t)" = 0 ] && grep -qxF "$(cat ref60)" o.$t && echo 1)"
done
say "20 threaded runs the same as one thread" "$(same o.same 20)"; say "two threads, either way" "$(same o.modes 2)"
say "a slow player, a slow game" "$(same o.slow 2)"; say "all on one CPU" "$(same o.one 2)"
say "50 starts and stops" "$([ ! -s o.quit ] && echo 1)"
for m in m1 m2; do say "mutant $m is caught" "$( (grep -q "WARNING: ThreadSanitizer" o.$m || ! grep -qxF "$(cat ref40)" o.$m) && echo 1)"; done
[ $bad = 0 ] && echo "ALL PASS: $(cat ref)" || { echo "FAILED (see $O)"; exit 1; }
