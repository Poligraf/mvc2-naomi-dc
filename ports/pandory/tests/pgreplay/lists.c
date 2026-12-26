/* lists.c  rd_gl1 and the recorder alone, on frames of the game's lists (MVC2_LISTS), for any CPU: no game, no GL.
 *   lists file [repeats] [-1 frame]     each frame's recording as a hash, and the time a frame
 * Built for ARM it runs under qemu, where count.c counts the instructions between two calls of mark(). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "rd.h"
#include "rd_list.h"
#include "rd_gl1.h"
#include "pg.h"

void host_log(const char* f, ...) { va_list a; if (!getenv("V")) return; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
#ifdef LISTS_STUBS
LISTS_STUBS
#endif
__attribute__((noinline)) void mark(void) { __asm__ volatile("" ::: "memory"); }

typedef struct { RD_FRAME* f; uint32_t pal[1024]; RD_FOG fog; } ONE;
static RD_TEXTURE tx[65536];

static int one(FILE* f, ONE* o) {
    int32_t h[5], k, m[7];
    int i, l;
    if (fread(h, sizeof h, 1, f) != 1) return 0;
    o->f = calloc(1, sizeof *o->f);
    fread(o->f->background, sizeof o->f->background, 1, f);
    fread(o->pal, sizeof o->pal, 1, f), fread(&o->fog, sizeof o->fog, 1, f);
    for (l = 0; l < RD_LISTS; l++) {
        o->f->ntris[l] = h[1 + l];
        o->f->tris[l] = o->f->pool + l * RD_MAX_TRIS;
        fread(o->f->tris[l], sizeof(RD_TRI), (size_t)h[1 + l], f);
    }
    o->f->nstates = h[4];
    static uint8_t had[65536];
    memset(had, 0, sizeof had);
    for (i = 0; i < h[4]; i++) {
        RD_STATE* s = &o->f->states[i];
        fread(&k, 4, 1, f);
        fread(s, offsetof(RD_STATE, tex), 1, f);
        fread(&s->palette, 2, 1, f);
        s->tex = NULL;
        if (k < 0) continue;
        s->tex = &tx[k];
        if (!had[k]) {
            RD_TEXTURE t;
            size_t b;
            had[k] = 1;
            memset(&t, 0, sizeof t);
            fread(m, sizeof m, 1, f);
            t.width = m[0], t.height = m[1], t.format = m[2], t.serial = (uint32_t)m[3], t.levels = m[4], t.corner = m[5];
            b = t.format >= RD_PAL4 ? 1 : 2;
            if (m[6]) { size_t n = b * t.width * t.height; t.texels = malloc(n); fread(t.texels, n, 1, f); }
            for (l = 1; l <= t.levels; l++) { size_t n = b * (t.width >> l) * (t.height >> l); void* p = malloc(n + 1); fread(p, n, 1, f); t.mip[l] = p; }
            tx[k] = t;      /* the later frames' texels: they are the same squares */
        }
    }
    return 1;
}

static uint64_t hash(uint64_t h, const void* p, size_t n) {
    const uint8_t* b = p;
    while (n--) h = (h ^ *b++) * 1099511628211ull;
    return h;
}

int main(int argc, char** argv) {
    static ONE o[64];
    static PG_FRAME pf;
    FILE* f = fopen(argv[1], "rb");
    int n = 0, i, r, reps = argc > 2 ? atoi(argv[2]) : 1, only = argc > 3 ? atoi(argv[3]) : -1;
    struct timespec a, b;
    if (f == NULL) return 2;
    while (n < 64 && one(f, &o[n])) n++;
    rd_gl1_options(getenv("W") ? getenv("W") : "less pool");
    rd_gl1_size(RD_WIDTH, RD_HEIGHT);
    pg_begin(&pf);
    if (!rd_gl1_init(pg_proc)) return 3;
    for (i = 0; i < n; i++) {
        double ms;
        if (only >= 0 && i != only) continue;
        rd_gl1_draw_frame(o[i].f, o[i].pal, &o[i].fog); pg_end(); pg_begin(&pf);      /* its textures sent */
        clock_gettime(CLOCK_MONOTONIC, &a);
        mark();
        for (r = 0; r < reps; r++) {
            pg_begin(&pf);
            rd_gl1_draw_frame(o[i].f, o[i].pal, &o[i].fog);
            pg_end();
        }
        mark();
        clock_gettime(CLOCK_MONOTONIC, &b);
        ms = ((b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6) / (reps ? reps : 1);
        printf("frame %d: tris %d %d %d, %u of %u draws, verts %zu, ops %016llx data %016llx", i, o[i].f->ntris[0], o[i].f->ntris[1], o[i].f->ntris[2],
               pf.draws, pf.draws_in, pf.verts.n / pf.stride, (unsigned long long)hash(14695981039346656037ull, pf.ops.p, pf.ops.n),
               (unsigned long long)hash(hash(14695981039346656037ull, pf.verts.p, pf.verts.n), pf.idx.p, pf.idx.n));
        if (getenv("T")) printf(" %.3f ms", ms);
        printf("\n");
    }
    rd_gl1_quit();
    return 0;
}
