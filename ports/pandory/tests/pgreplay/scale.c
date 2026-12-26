/* scale.c  The game's frames (MVC2_LISTS) through pandory_gl.c with the PC's OpenGL ES 2 in a window of any size.
 *   PG_WIN=1280x720 [MVC2_SCALE=fit] scale lists out     out.0.raw...: each frame as the window has it (RGBA, from the top) */
#define pg_test_shown unused_shown
#define pg_test_play unused_play
#define THREADS_MAIN threads_main
#include "threads.c"
#undef main
#undef pg_test_shown
#undef pg_test_play
#include "pg.h"
static const char* out;
static int shot, ends[64], nends;
void pg_test_play(const PG_FRAME* f) { (void)f; }
void pg_test_shown(int w, int h) {
    static int n;
    uint8_t* px; char name[300]; FILE* f; int y;
    if (++n % 3 != 0) return;           /* a list is shown three times: each of the screen's buffers has it */
    px = malloc((size_t)w * h * 4);
    pg_back_read(w, h, px);
    snprintf(name, sizeof name, "%s.%d.raw", out, shot++);
    if ((f = fopen(name, "wb")) != NULL) {
        for (y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 4, 4, (size_t)w, f);
        fclose(f);
    }
    free(px);
}
int main(int argc, char** argv) {
    static ONE o[64]; static uint32_t pic[RD_WIDTH * RD_HEIGHT];
    FILE* f = fopen(argv[1], "rb"); int n = 0, i, l, k;
    out = argv[2];
    setenv("MVC2_SHOW", "0", 1);
    while (n < 64 && one(f, &o[n])) n++;
    for (k = 0; k < NL_MAX_TEX; k++) nl_tex[k].tex = tx[k];
    if (!mister_gl_init()) return 3;
    rd_begin_frame();
    for (i = 0; i < n * 3; i++) {
        const ONE* w = &o[i / 3];
        for (l = 0; l < RD_LISTS; l++) { memcpy(rd_frame->tris[l], w->f->tris[l], sizeof(RD_TRI) * (size_t)w->f->ntris[l]); rd_frame->ntris[l] = w->f->ntris[l]; }
        for (k = 0; k < w->f->nstates; k++) { rd_frame->states[k] = w->f->states[k]; if (w->f->states[k].tex) rd_frame->states[k].tex = &nl_tex[w->f->states[k].tex - tx].tex; }
        rd_frame->nstates = w->f->nstates;
        memcpy(rd_frame->background, w->f->background, sizeof rd_frame->background);
        if (memcmp(rd_palette, w->pal, sizeof w->pal)) { memcpy(rd_palette, w->pal, sizeof w->pal); rd_palette_serial++; }
        rd_fog = w->fog;
        if (mister_gl_piped()) { mister_gl_next(); mister_gl_hand((unsigned)i + 1); } else { mister_gl_draw(); mister_gl_swap(); rd_begin_frame(); }
    }
    for (k = 0; k < RD_WIDTH * RD_HEIGHT; k++) pic[k] = 0xFF000000u | (uint32_t)(k * 2654435761u >> 8);     /* the menu's kind */
    for (i = 0; i < 3; i++) mister_gl_show(pic);
    mister_gl_exit();
    return 0;
}
