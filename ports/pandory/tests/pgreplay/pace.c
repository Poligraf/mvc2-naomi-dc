/* pace.c  pandory_gl.c's pacing in real time, with the times measured on the device in the place of its game, CPU and GPU,
 * and a panel of 59.52 Hz: the refreshes lost, and how long from a game frame's start to its picture.
 *   PACE=1 pace lists frames game build show peak every      (us; one show in `every` takes `peak`, 0: none) */
#define main lists_main
#include "lists.c"
#undef main
#include <unistd.h>
#include "nl/nl_port.h"
#include "mister_front.h"
NL_TEX nl_tex[NL_MAX_TEX];
int nl_tex_fresh;
#define REFRESH 16800
static int c_game, c_build, c_show, c_peak, c_every;
static uint64_t t0, began[65536], done_at[65536];
static volatile unsigned shows;
uint64_t mister_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }
static void until(uint64_t us) { struct timespec t = { (time_t)(us / 1000000), (long)(us % 1000000) * 1000 }; clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL); }
static int vary(unsigned* s, int us) { return us + (int)(rand_r(s) % 21 - 10) * us / 100; }
void pg_test_play(const PG_FRAME* f) {
    static unsigned s = 7;
    unsigned n = shows;
    uint64_t now = mister_us();
    (void)f;
    until(now + (c_every && n % c_every == c_every - 1 ? c_peak : vary(&s, c_show)));
    now = mister_us() - t0;
    until(t0 + (now / REFRESH + 1) * REFRESH);
    done_at[n] = (mister_us() - t0) / REFRESH;
    shows = n + 1;
}
void pg_test_build(void) { static unsigned s = 5, n; until(mister_us() + vary(&s, ++n % 150 == 0 ? c_build * 3 / 2 : c_build)); }

int main(int argc, char** argv) {
    static ONE o[1];
    FILE* f = fopen(argv[1], "rb");
    int i, l, k, frames = atoi(argv[2]), lost = 0, worst = 0, late = 0;
    unsigned s = 3;
    double delay = 0;
    if (argc < 8 || f == NULL || !one(f, &o[0])) return 2;
    c_game = atoi(argv[3]), c_build = atoi(argv[4]), c_show = atoi(argv[5]), c_peak = atoi(argv[6]), c_every = atoi(argv[7]);
    setenv("MVC2_GL", "null", 1);
    for (k = 0; k < NL_MAX_TEX; k++) nl_tex[k].tex = tx[k];
    t0 = mister_us();
    if (!mister_gl_init()) return 3;
    rd_begin_frame();
    for (i = 0; i < frames; i++) {
        began[i] = mister_us() - t0;
        for (l = 0; l < RD_LISTS; l++) {        /* a small part of the frame: its time is the sleep's */
            int m = o[0].f->ntris[l] < 40 ? o[0].f->ntris[l] : 40;
            memcpy(rd_frame->tris[l], o[0].f->tris[l], sizeof(RD_TRI) * (size_t)m), rd_frame->ntris[l] = m;
        }
        for (k = 0; k < o[0].f->nstates; k++) {
            rd_frame->states[k] = o[0].f->states[k];
            if (rd_frame->states[k].tex) rd_frame->states[k].tex = &nl_tex[o[0].f->states[k].tex - tx].tex;
        }
        rd_frame->nstates = o[0].f->nstates;
        memcpy(rd_frame->background, o[0].f->background, sizeof rd_frame->background);
        until(mister_us() + vary(&s, c_game));
        mister_gl_hand((unsigned)i + 1);
        mister_gl_next();
    }
    mister_gl_exit();
    for (i = 200; i < (int)shows; i++) {
        int gap = (int)(done_at[i] - done_at[i - 1]) - 1;
        long d = i > 200 ? (long)(began[i] - began[i - 1]) : 0;
        lost += gap, worst = gap > worst ? gap : worst, late += d > 25000;
        delay += (double)done_at[i] * REFRESH - (double)began[i];
    }
    printf("%d refreshes lost of %d (most at once %d), %d game frames over 25 ms, %.1f ms from input to picture\n", lost, (int)shows - 200, worst,
           late, delay / 1000 / ((int)shows - 200));
    return 0;
}
