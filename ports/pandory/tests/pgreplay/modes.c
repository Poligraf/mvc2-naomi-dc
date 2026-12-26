/* rd_gl1 on the PC: one textured quad per shading mode, native GL against gl4es on GLES2 */
#include <SDL.h>
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rd.h"
#include "rd_gl1.h"
#include "rd_list.h"
#include "pg.h"
void host_log(const char* f, ...) { va_list a; va_start(a, f); fputs("log: ", stderr); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
extern RD_FOG rd_fog;
static void* lib;
static void* proc(const char* n) { void* p = lib ? dlsym(lib, n) : NULL; return p ? p : (void*)SDL_GL_GetProcAddress(n); }
int main(int argc, char** argv) {
    int pg = argc > 1 && strcmp(argv[1], "pg") == 0; static PG_FRAME pf; int gles = pg || (argc > 1 && strcmp(argv[1], "gl4es") == 0), fmt, shading, ta, k;
    SDL_Window* w; SDL_GLContext c;
    static uint16_t texels[3][32 * 32];
    static RD_TEXTURE tex[3];
    static uint32_t px[RD_WIDTH * RD_HEIGHT];
    SDL_Init(SDL_INIT_VIDEO);
    if (gles) {
        setenv("LIBGL_ES", "2", 1); setenv("LIBGL_NOBANNER", "1", 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    } else {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    }
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24); SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    w = SDL_CreateWindow("t", 0, 0, RD_WIDTH, RD_HEIGHT, SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
    if (!w) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 2; }
    c = SDL_GL_CreateContext(w);
    if (!c) { fprintf(stderr, "context: %s\n", SDL_GetError()); return 2; }
    if (gles && !pg) {
        lib = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 2; }
    }
    rd_gl1_options(getenv("W") ? getenv("W") : "less pool mips");
    rd_gl1_size(RD_WIDTH, RD_HEIGHT);
    if (pg) { if (!pg_back_init((void*(*)(const char*))SDL_GL_GetProcAddress)) return 2; pg_begin(&pf); }
    if (!rd_gl1_init(pg ? pg_proc : proc)) { fprintf(stderr, "init failed\n"); return 2; }
    /* textures: top half orange with alpha 15/15, bottom half teal with alpha 8/15 (4444), (1555: alpha bit 1 and 0), 565 opaque */
    for (k = 0; k < 32 * 32; k++) {
        int top = k < 16 * 32;
        texels[0][k] = top ? 0x8000 | 31 << 10 | 16 << 5 | 2 : 0x0000 | 2 << 10 | 20 << 5 | 20;      /* 1555 */
        texels[1][k] = top ? 31 << 11 | 32 << 5 | 2 : 2 << 11 | 40 << 5 | 20;                           /* 565 */
        texels[2][k] = top ? 0xFF92 /* a=F r=F g=9 b=2 */ : 0x8 << 12 | 0x2 << 8 | 0xA << 4 | 0xA;     /* 4444 */
    }
    for (k = 0; k < 3; k++) { tex[k].width = tex[k].height = 32; tex[k].format = k; tex[k].texels = texels[k]; tex[k].serial = 1 + k; }
    { float ft[256]; int q; for (q = 0; q < 256; q++) ft[q] = q / 255.0f; rd_fog_table(ft); rd_fog_color(0xFF2060C0u); rd_fog_density(0xFF07); }
    for (int fg = 0; fg < 3; fg++) for (int of = 0; of < 2; of++) for (fmt = 0; fmt < 3; fmt++) for (shading = 0; shading < 4; shading++) for (ta = 0; ta < 2; ta++) {
        RD_STATE s; RD_VTX v[4]; int i; uint32_t a, b;
        memset(&s, 0, sizeof s);
        s.list = RD_TRANS; s.depth = RD_ALWAYS; s.src = RD_SRC_ALPHA; s.dst = RD_INV_SRC_ALPHA; s.shading = (uint8_t)shading;
        s.use_alpha = 1; s.tex_alpha = (uint8_t)ta; s.fog = fg == 0 ? RD_FOG_NONE : fg == 1 ? RD_FOG_TABLE : RD_FOG_TABLE2; s.offset = (uint8_t)of; s.tex = &tex[fmt]; s.origin = RD_FRONT;
        for (i = 0; i < 4; i++) {
            v[i].x = (float)(100 + (i == 1 || i == 2) * 200); v[i].y = (float)(100 + (i >= 2) * 200); v[i].z = 0.3f + 0.2f * i;
            v[i].u = (float)(i == 1 || i == 2); v[i].v = (float)(i >= 2); v[i].base = 0xFF808080u /* grey primary */; v[i].offset = of ? 0xFF102030u : 0;
        }
        if (pg) { pg_end(); pg_back_play(&pf); pg_begin(&pf); } rd_begin_frame(); rd_background(0xFF303030u);
        rd_quad(&s, v);
        rd_gl1_end_frame(); if (pg) { pg_end(); pg_back_play(&pf); pg_begin(&pf); }
        {
            void (*rp)(int, int, int, int, unsigned, unsigned, void*) = proc("glReadPixels");
            unsigned (*ge)(void) = proc("glGetError");
            void (*fin)(void) = proc("glFinish");
            uint8_t q[2][4]; unsigned e;
            if (!pg) fin();
            (pg ? (void(*)(int,int,int,int,unsigned,unsigned,void*))SDL_GL_GetProcAddress("glReadPixels") : rp)(200, RD_HEIGHT - 1 - 150, 1, 1, 0x1908, 0x1401, q[0]);   /* RGBA, UNSIGNED_BYTE; GL rows from the bottom */
            (pg ? (void(*)(int,int,int,int,unsigned,unsigned,void*))SDL_GL_GetProcAddress("glReadPixels") : rp)(200, RD_HEIGHT - 1 - 250, 1, 1, 0x1908, 0x1401, q[1]);
            { uint8_t z[4] = {7,7,7,7}; (pg ? (void(*)(int,int,int,int,unsigned,unsigned,void*))SDL_GL_GetProcAddress("glReadPixels") : rp)(5, 5, 1, 1, 0x1908, 0x1401, z); if (shading == 0 && fmt == 0 && ta == 0) fprintf(stderr, "corner %02x%02x%02x%02x\n", z[0], z[1], z[2], z[3]); }
            e = pg ? 0 : ge();
            a = 0xFF000000u | q[0][0] << 16 | q[0][1] << 8 | q[0][2]; b = 0xFF000000u | q[1][0] << 16 | q[1][1] << 8 | q[1][2];
            if (e) fprintf(stderr, "glGetError 0x%x\n", e);
        }
        printf("%-6s fog %d off %d fmt %d shading %d tex_alpha %d: top %08x bottom %08x\n", pg ? "pg" : gles ? "gl4es" : "native", fg, of, fmt, shading, ta, a, b);
        SDL_GL_SwapWindow(w);
    }
    return 0;
}
