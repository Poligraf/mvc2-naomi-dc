/* threads.c  pandory_gl.c's three threads on frames of the game's lists (MVC2_LISTS), on a PC, no game and no GL.
 *   threads file frames      prints a hash of all that was played, in order: the same whatever MVC2_PIPE and MVC2_SHOW are
 * SLOW_GAME / SLOW_PLAY=us: a random wait up to that before each. Built with -fsanitize=thread by threads_test.sh. */
#define main lists_main
#include "lists.c"
#undef main
#ifdef THREADS_MAIN                 /* scale.c has its own */
#define main THREADS_MAIN
#endif
#include <unistd.h>
#include "nl/nl_port.h"
#include "mister_front.h"
NL_TEX nl_tex[NL_MAX_TEX];
int nl_tex_fresh;

static uint64_t all = 14695981039346656037ull;
static unsigned plays;
static int slow(const char* n) { return getenv(n) ? atoi(getenv(n)) : 0; }
void pg_test_play(const PG_FRAME* f) {
    static unsigned seed = 7;
    if (slow("SLOW_PLAY")) usleep(rand_r(&seed) % slow("SLOW_PLAY"));
    all = hash(hash(hash(hash(all, f->pre.p, f->pre.n), f->ops.p, f->ops.n), f->verts.p, f->verts.n), f->idx.p, f->idx.n);
    plays++;
}
void pg_test_build(void) {}
void pg_test_shown(int w, int h) { (void)w; (void)h; }
uint64_t mister_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ull + t.tv_nsec / 1000; }

int main(int argc, char** argv) {
    static ONE o[64];
    static uint32_t pic[RD_WIDTH * RD_HEIGHT];
    FILE* f = fopen(argv[1], "rb");
    int n = 0, i, l, k, frames = argc > 2 ? atoi(argv[2]) : 50;
    unsigned seed = 3;
    if (f == NULL) return 2;
    while (n < 64 && one(f, &o[n])) n++;
    setenv("MVC2_GL", "null", 1);
    for (k = 0; k < NL_MAX_TEX; k++) nl_tex[k].tex = tx[k];
    if (!mister_gl_init()) return 3;
    rd_begin_frame();
    for (i = 0; i < frames; i++) {
        const ONE* w = &o[i % n];
        if (i % 37 == 36) {             /* the test menu's kind: a whole picture */
            for (k = 0; k < RD_WIDTH * RD_HEIGHT; k++) pic[k] = 0xFF000000u | (uint32_t)(k * i);
            mister_gl_show(pic);
            continue;
        }
        for (l = 0; l < RD_LISTS; l++) {
            memcpy(rd_frame->tris[l], w->f->tris[l], sizeof(RD_TRI) * (size_t)w->f->ntris[l]);
            rd_frame->ntris[l] = w->f->ntris[l];
        }
        for (k = 0; k < w->f->nstates; k++) {
            rd_frame->states[k] = w->f->states[k];
            if (w->f->states[k].tex) rd_frame->states[k].tex = &nl_tex[w->f->states[k].tex - tx].tex;
        }
        rd_frame->nstates = w->f->nstates;
        memcpy(rd_frame->background, w->f->background, sizeof rd_frame->background);
        if (memcmp(rd_palette, w->pal, sizeof w->pal)) { memcpy(rd_palette, w->pal, sizeof w->pal); rd_palette_serial++; }
        rd_fog = w->fog;
        if (slow("SLOW_GAME")) usleep(rand_r(&seed) % slow("SLOW_GAME"));
        if (mister_gl_piped()) { mister_gl_next(); mister_gl_hand((unsigned)i + 1);     /* 0 is "never" to take() */ }
        else { mister_gl_draw(); mister_gl_swap(); rd_begin_frame(); }
        mister_gl_stats(); mister_gl_draw_us();
        { RD_GL1_MEMORY m; mister_gl_memory(&m); }
    }
    mister_gl_exit();
    printf("%u played, %016llx\n", plays, (unsigned long long)all);
    return 0;
}
