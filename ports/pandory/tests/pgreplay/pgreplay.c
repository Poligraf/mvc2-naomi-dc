/* pgreplay.c  A trace of the Pandory front end (MVC2_TRACE) played on a PC with OpenGL ES 2, and compared with the
 * software renderer's pictures of the same frames.
 *   pgreplay trace [-o dir] frame=soft.bmp ...     each trace frame against the picture (the frames beside it tried too)
 *   pgreplay trace -s                              what a frame costs in draws, uploads and vertices
 */
#include <SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pg.h"

void host_log(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
static void* proc(const char* n) { return SDL_GL_GetProcAddress(n); }

static int get(PG_BUF* b, FILE* f, uint32_t n) {
    if (n > b->room) {
        b->p = realloc(b->p, n), b->room = n;
    }
    b->n = n;
    return n == 0 || fread(b->p, n, 1, f) == 1;
}

int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "rb");
    static PG_FRAME fr;
    static uint8_t px[640 * 480 * 4];
    const char* out = NULL;
    int stats = 0, i, k;
    struct { int at; SDL_Surface* s; double best; int off; long far; } want[64];
    int nwant = 0;
    uint32_t v[9], n;
    SDL_Window* w;
    for (i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-s") == 0) stats = 1;
        else if (strcmp(argv[i], "-o") == 0) out = argv[++i];
        else if (strchr(argv[i], '=')) {
            SDL_Surface* s = SDL_LoadBMP(strchr(argv[i], '=') + 1);
            want[nwant].at = atoi(argv[i]);
            want[nwant].s = s ? SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_ABGR8888, 0) : NULL;
            want[nwant].best = 1e9;
            nwant += want[nwant].s != NULL;
        }
    }
    if (f == NULL) return 2;
    SDL_Init(SDL_INIT_VIDEO);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    w = SDL_CreateWindow("pgreplay", 0, 0, 640, 480, SDL_WINDOW_OPENGL);
    if (w == NULL || SDL_GL_CreateContext(w) == NULL || !pg_back_init(proc)) { fprintf(stderr, "%s\n", SDL_GetError()); return 2; }
    while (fread(v, sizeof v, 1, f) == 1 && v[0] == 0x31474750u) {
        fr.stride = v[2];
        for (k = 0; k < 4; k++) fr.off[k] = v[3 + k];
        if (fread(&n, 4, 1, f) != 1 || !get(&fr.pre, f, n) || fread(&n, 4, 1, f) != 1 || !get(&fr.ops, f, n) ||
            !get(&fr.verts, f, v[7]) || !get(&fr.idx, f, v[8])) break;
        pg_back_play(&fr);
        if (stats && v[7] && v[1] % 50 == 0) {
            int d = 0, up = 0; size_t at;
            for (at = 0; at < fr.ops.n; at += ((PG_HEAD*)(fr.ops.p + at))->size) d += ((PG_HEAD*)(fr.ops.p + at))->op == PG_DRAW, up += ((PG_HEAD*)(fr.ops.p + at))->op <= PG_TEXSUB;
            printf("frame %u: %d draws, %zu bytes of uploads before and %d among them, %zu vertices, %zu indices\n", v[1], d, fr.pre.n, up, fr.verts.n / fr.stride, fr.idx.n / 2);
        }
        for (i = 0; i < nwant; i++) if (v[7] && abs((int)v[1] - want[i].at) <= 2) {
            double sum = 0; long far = 0; int x, y, c;
            pg_back_read(640, 480, px);
            for (y = 0; y < 480; y++) {
                const uint8_t* a = px + (479 - y) * 640 * 4, * b = (uint8_t*)want[i].s->pixels + y * want[i].s->pitch;
                for (x = 0; x < 640; x++) {
                    int m = 0;
                    for (c = 0; c < 3; c++) { int e = abs(a[x * 4 + c] - b[x * 4 + c]); sum += e; m = e > m ? e : m; }
                    far += m > 24;
                }
            }
            if (sum < want[i].best) {
                want[i].best = sum, want[i].off = (int)v[1] - want[i].at, want[i].far = far;
                if (out) {
                    char name[512]; SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ABGR8888);
                    for (y = 0; y < 480; y++) memcpy((uint8_t*)s->pixels + y * s->pitch, px + (479 - y) * 640 * 4, 640 * 4);
                    snprintf(name, sizeof name, "%s/gl_%d.bmp", out, want[i].at); SDL_SaveBMP(s, name); SDL_FreeSurface(s);
                }
            }
        }
    }
    printf("%d programs, GL error 0x%x\n", pg_back_programs, ((unsigned(*)(void))proc("glGetError"))());
    for (i = 0; i < nwant; i++)
        printf("frame %d (%+d): mean difference %.3f of 255, %.2f%% of the pixels off by more than 24\n", want[i].at, want[i].off,
               want[i].best / (640 * 480 * 3), want[i].far * 100.0 / (640 * 480));
    return 0;
}
