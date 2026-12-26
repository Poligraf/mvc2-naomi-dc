/* pg_back.c  A frame recorded by pg_front.c played with OpenGL ES 2 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pg.h"
#include "naomi_host.h"

#define ES(X) \
    X(void, Viewport, (int, int, int, int)) X(void, Scissor, (int, int, int, int)) X(void, ClearColor, (float, float, float, float)) X(void, ClearDepthf, (float)) \
    X(void, ClearStencil, (int)) X(void, Clear, (unsigned)) X(void, Enable, (unsigned)) X(void, Disable, (unsigned)) \
    X(void, DepthFunc, (unsigned)) X(void, DepthMask, (unsigned char)) X(void, BlendFunc, (unsigned, unsigned)) \
    X(void, GenTextures, (int, unsigned*)) X(void, DeleteTextures, (int, const unsigned*)) X(void, BindTexture, (unsigned, unsigned)) \
    X(void, TexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void*)) \
    X(void, TexSubImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void*)) \
    X(void, TexParameteri, (unsigned, unsigned, int)) X(void, PixelStorei, (unsigned, int)) X(void, ActiveTexture, (unsigned)) \
    X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char* const*, const int*)) \
    X(void, CompileShader, (unsigned)) X(void, GetShaderiv, (unsigned, unsigned, int*)) \
    X(void, GetShaderInfoLog, (unsigned, int, int*, char*)) X(unsigned, CreateProgram, (void)) X(void, AttachShader, (unsigned, unsigned)) \
    X(void, BindAttribLocation, (unsigned, unsigned, const char*)) X(void, LinkProgram, (unsigned)) \
    X(void, GetProgramiv, (unsigned, unsigned, int*)) X(void, UseProgram, (unsigned)) X(int, GetUniformLocation, (unsigned, const char*)) \
    X(void, Uniform1i, (int, int)) X(void, Uniform4f, (int, float, float, float, float)) X(void, GenBuffers, (int, unsigned*)) \
    X(void, BindBuffer, (unsigned, unsigned)) X(void, BufferData, (unsigned, long, const void*, unsigned)) \
    X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void*)) \
    X(void, EnableVertexAttribArray, (unsigned)) X(void, DisableVertexAttribArray, (unsigned)) \
    X(void, DrawElements, (unsigned, int, unsigned, const void*)) \
    X(void, ReadPixels, (int, int, int, int, unsigned, unsigned, void*)) X(unsigned, GetError, (void)) \
    X(const unsigned char*, GetString, (unsigned))
#define PTR(r, n, a) static r (*gl##n) a;
ES(PTR)

/* ---- textures ---- */

typedef struct {
    unsigned name;
    int w, h, min;
    uint32_t levels;                /* those sent, a bit each */
    int min_set;
} TEX;
static TEX* tx;
static uint32_t ntx;
static unsigned bound[3];
static int act = -1;

static void activate(int u) {
    if (act != u) {
        act = u;
        glActiveTexture(0x84C0 + (unsigned)u);
    }
}

static void bind(int u, unsigned name) {
    if (bound[u] != name) {
        activate(u);
        bound[u] = name;
        glBindTexture(0x0DE1, name);
    }
}

static TEX* tex_of(uint32_t id) {
    if (id >= ntx) {
        uint32_t n = id * 2 + 1024;
        TEX* p = realloc(tx, n * sizeof *p);
        if (p == NULL) {
            return NULL;
        }
        memset(p + ntx, 0, (n - ntx) * sizeof *p);
        tx = p, ntx = n;
    }
    if (tx[id].name == 0) {
        glGenTextures(1, &tx[id].name);
        tx[id].min = 0x2702;        /* the GL's default */
        tx[id].min_set = 0x2702;
    }
    return &tx[id];
}

/* the minifying filter asked for, but its unmipped one while the levels down to 1x1 are not all there: ES 2 has no
   MAX_LEVEL, and samples such a texture black */
static void min_apply(TEX* t) {
    int m = t->min, s = t->w > t->h ? t->w : t->h, n = 1;
    while (s > 1) {
        s >>= 1, n++;
    }
    if (m >= 0x2700 && (t->levels & ((1u << n) - 1)) != (1u << n) - 1) {
        m = m & 1 ? 0x2601 : 0x2600;
    }
    if (m != t->min_set) {
        t->min_set = m;
        glTexParameteri(0x0DE1, 0x2801, m);
    }
}

static void tex_op(const PG_TEX* o) {
    static const unsigned format[4] = { 0x1908, 0x1907, 0x1908, 0x1908 }, type[4] = { 0x1401, 0x8363, 0x8033, 0x8034 };
    TEX* t = tex_of(o->id);
    if (t == NULL) {
        return;
    }
    bind(0, t->name);
    activate(0);
    if (o->h.op == PG_TEXIMG) {
        glTexImage2D(0x0DE1, o->level, (int)format[o->fmt], o->w, o->h_, 0, format[o->fmt], type[o->fmt], o->has ? o + 1 : NULL);
        if (o->level == 0) {
            if (t->w != o->w || t->h != o->h_) {
                t->levels = 0;
            }
            t->w = o->w, t->h = o->h_;
        }
        t->levels |= 1u << o->level;
        min_apply(t);
    } else if (o->has) {
        glTexSubImage2D(0x0DE1, o->level, o->x, o->y, o->w, o->h_, format[o->fmt], type[o->fmt], o + 1);
    }
}

/* ---- programs ---- */

typedef struct {
    uint64_t key;
    unsigned name;
    int view, col[3], st;
    uint32_t col_is[3];
    float view_is[4];
} PROG;
#define PROGS 256
static int warm;                     /* the known ones are made */
static PROG progs[PROGS];
int pg_back_programs;

static const char* vec(int s, int u, char* buf, const char* prev) {
    if (s == 0) sprintf(buf, "t%d", u);
    else if (s == 1) sprintf(buf, "c%d", u);
    else strcpy(buf, s == 2 ? "v_col" : prev);
    return buf;
}

static void fragment(uint64_t key, char* s, int* st) {
    int u, i, n = 0;
    char prev[8] = "v_col", a[3][8];
    *st = 0;
    n += sprintf(s + n, "precision mediump float;\nvarying lowp vec4 v_col;\nvarying vec2 v_uv;\nvarying vec2 v_st;\n%s", key & PG_PRE ? "varying lowp float v_k;\n" : "");
    for (u = 0; u < 3; u++) {
        n += sprintf(s + n, "uniform sampler2D s%d;\nuniform lowp vec4 c%d;\n", u, u);
    }
    n += sprintf(s + n, "void main() {\n");
    for (u = 0; u < 3; u++) {
        uint32_t k = (uint32_t)(key >> (20 * u)) & 0xFFFFF;
        int fn = (int)(k >> PG_FN_SHIFT & 3), af = (int)(k >> PG_AFN_SHIFT & 3), reads = 0;
        static const int args[4] = { 1, 2, 2, 3 };
        char r[3][16], q[3][16];
        if (!(k & PG_ON)) {
            continue;
        }
        for (i = 0; i < args[fn]; i++) {
            int src = (int)(k >> (PG_SRC_SHIFT + 2 * i) & 3);
            reads |= src == 0;
            sprintf(r[i], "%s.%s", vec(src, u, a[i], prev), k >> (PG_OP_SHIFT + i) & 1 ? "aaa" : "rgb");
        }
        for (i = 0; i < args[af]; i++) {
            int src = (int)(k >> (PG_ASRC_SHIFT + 2 * i) & 3);
            reads |= src == 0;
            sprintf(q[i], "%s.a", vec(src, u, a[i], prev));
        }
        if (reads) {
            int bias = u == 0 ? (int)(key >> PG_BIAS_SHIFT & 3) : 0;
            n += sprintf(s + n, "lowp vec4 t%d = texture2D(s%d, %s%s);\n", u, u, u == 2 ? "v_st" : "v_uv",
                         bias == 0 ? "" : bias == 1 ? ", -1.0" : bias == 2 ? ", -2.0" : ", -4.0");
            *st |= u == 2;
        }
        n += sprintf(s + n, "lowp vec4 r%d;\n", u);
        n += fn == 0 ? sprintf(s + n, "r%d.rgb = %s;\n", u, r[0])
           : fn == 1 ? sprintf(s + n, "r%d.rgb = %s * %s;\n", u, r[0], r[1])
           : fn == 2 ? sprintf(s + n, "r%d.rgb = clamp(%s + %s, 0.0, 1.0);\n", u, r[0], r[1])
           : sprintf(s + n, "r%d.rgb = mix(%s, %s, %s);\n", u, r[1], r[0], r[2]);
        n += af == 0 ? sprintf(s + n, "r%d.a = %s;\n", u, q[0])
           : af == 1 ? sprintf(s + n, "r%d.a = %s * %s;\n", u, q[0], q[1])
           : af == 2 ? sprintf(s + n, "r%d.a = clamp(%s + %s, 0.0, 1.0);\n", u, q[0], q[1])
           : sprintf(s + n, "r%d.a = mix(%s, %s, %s);\n", u, q[1], q[0], q[2]);
        sprintf(prev, "r%d", u);
    }
    if (key & PG_ATEST) {
        n += sprintf(s + n, "if (%s.a < 0.5) discard;\n", prev);
    }
    sprintf(s + n, key & PG_PRE ? "gl_FragColor = vec4(%s.rgb * %s.a, %s.a * v_k);\n}\n" : "gl_FragColor = %s;\n}\n", prev, prev, prev);
}

static unsigned shader(unsigned kind, const char* text) {
    unsigned s = glCreateShader(kind);
    int ok = 0;
    glShaderSource(s, 1, &text, NULL);
    glCompileShader(s);
    glGetShaderiv(s, 0x8B81, &ok);
    if (!ok) {
        char log[512] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        host_log("pg: a shader did not compile: %s\n%s", log, text);
    }
    return s;
}

static PROG* program(uint64_t key) {
    static PROG* same;
    char s[2048], name[8], v[768];
    uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 56) % PROGS;
    PROG* p;
    int i, ok = 0;
    if (same != NULL && same->key == key && same->name != 0) {
        return same;
    }
    for (i = 0; i < PROGS && progs[h].name != 0; i++, h = (h + 1) % PROGS) {
        if (progs[h].key == key) {
            return same = &progs[h];
        }
    }
    if (i == PROGS) {
        return &progs[0];
    }
    p = &progs[h];
    memset(p, 0, sizeof *p);
    p->key = key;
    fragment(key, s, &p->st);
    sprintf(v, "attribute vec4 a_pos;\nattribute vec4 a_col;\nattribute vec2 a_uv;\n%suniform vec4 view;\n"
               "varying lowp vec4 v_col;\nvarying vec2 v_uv;\nvarying vec2 v_st;\n%svoid main() {\n%s"
               "gl_Position = vec4(p.xy * view.xy + p.ww * view.zw, p.zw);\nv_col = a_col;\nv_uv = a_uv;\n%s}\n",
            p->st ? "attribute vec2 a_st;\n" : "", key & PG_PRE ? "varying lowp float v_k;\n" : "",
            key & PG_PRE ? "float k = step(0.0, a_pos.w);\nvec4 p = a_pos * (2.0 * k - 1.0);\nv_k = k;\n" : "vec4 p = a_pos;\n",
            p->st ? "v_st = a_st;\n" : "v_st = a_uv;\n");
    p->name = glCreateProgram();
    glAttachShader(p->name, shader(0x8B31, v));
    glAttachShader(p->name, shader(0x8B30, s));
    glBindAttribLocation(p->name, 0, "a_pos");
    glBindAttribLocation(p->name, 1, "a_col");
    glBindAttribLocation(p->name, 2, "a_uv");
    glBindAttribLocation(p->name, 3, "a_st");
    glLinkProgram(p->name);
    glGetProgramiv(p->name, 0x8B82, &ok);
    if (!ok) {
        host_log("pg: the program for %08x%08x did not link", (unsigned)(key >> 32), (unsigned)key);
    }
    glUseProgram(p->name);
    p->view = glGetUniformLocation(p->name, "view");
    for (i = 0; i < 3; i++) {
        sprintf(name, "s%d", i);
        glUniform1i(glGetUniformLocation(p->name, name), i);
        sprintf(name, "c%d", i);
        p->col[i] = glGetUniformLocation(p->name, name);
        p->col_is[i] = 0;
        glUniform4f(p->col[i], 0, 0, 0, 0);
    }
    pg_back_programs++;
    if (warm) {
        host_log("pg: a program made in play: 0x%08x%08x", (unsigned)(key >> 32), (unsigned)key);
    }
    return same = p;
}

/* the shading the intro, the character select and a fight use, compiled at the start and not at its first draw, which
   would hold a frame up; one that is not here is logged as it comes */
static const uint64_t known[] = {
    0x8000000000021043ull, 0x0000000000004043ull, 0x0000000000000000ull, 0x8000000000000000ull, 0x8000000000000043ull,
    0x00C86F0000004043ull, 0x80C86F0000021043ull, 0x80C86F0000000043ull, 0x8000000000025043ull, 0x80C86F0000025043ull,
    0x0000000000000001ull, 0x00C86F0000000000ull,
};

/* ---- a frame ---- */

static unsigned bufs[6];
static int turn, use_vbo = 1, st_on;
static struct { unsigned prog; int blend, src, dst, func, mask; } now;
static float view[4];

int pg_back_init(void* (*proc)(const char*)) {
    int missing = 0;
    size_t i;
#define GET(r, n, a) if ((gl##n = (r (*) a)proc("gl" #n)) == NULL) { host_log("pg: no gl" #n); missing++; }
    ES(GET)
    if (missing) {
        return 0;
    }
    if (getenv("MVC2_VBO") != NULL) {
        use_vbo = atoi(getenv("MVC2_VBO"));
    }
    host_log("pg: OpenGL ES 2 straight: %s, %s, %s; vertices %s", glGetString(0x1F00), glGetString(0x1F01), glGetString(0x1F02),
             use_vbo ? "in buffer objects" : "from memory");
    memset(progs, 0, sizeof progs);
    pg_back_programs = 0;
    memset(bound, 0, sizeof bound);
    act = -1;
    memset(&now, 0xFF, sizeof now);
    glGenBuffers(6, bufs);
    glPixelStorei(0x0CF5, 1);
    glDisable(0x0B44), glDisable(0x0BD0), glDisable(0x0C11);
    glEnable(0x0B71);
    glClearStencil(0);
    glEnableVertexAttribArray(0), glEnableVertexAttribArray(1), glEnableVertexAttribArray(2);
    st_on = 0;
    warm = 0;
    for (i = 0; i < sizeof known / sizeof known[0]; i++) {
        program(known[i]);
    }
    warm = 1;
    return 1;
}

static void draw(const PG_DRW* d) {
    PROG* p = program((uint64_t)d->key[1] << 32 | d->key[0] | (d->pre ? PG_PRE : 0));
    int i;
    if (now.prog != p->name) {
        now.prog = p->name;
        glUseProgram(p->name);
    }
    if (memcmp(p->view_is, view, sizeof view) != 0) {
        memcpy(p->view_is, view, sizeof view);
        glUniform4f(p->view, view[0], view[1], view[2], view[3]);
    }
    for (i = 0; i < 3; i++) {
        if (d->tex[i] != 0 && d->tex[i] < ntx) {
            bind(i, tx[d->tex[i]].name);
        }
        if (p->col_is[i] != d->col[i]) {
            uint32_t c = p->col_is[i] = d->col[i];
            glUniform4f(p->col[i], (c & 255) / 255.0f, (c >> 8 & 255) / 255.0f, (c >> 16 & 255) / 255.0f, (c >> 24) / 255.0f);
        }
    }
    if (now.blend != d->blend) {
        now.blend = d->blend;
        (d->blend ? glEnable : glDisable)(0x0BE2);
    }
    if (d->blend && (now.src != d->src || now.dst != d->dst)) {
        now.src = d->src, now.dst = d->dst;
        glBlendFunc(d->src, d->dst);
    }
    if (now.func != d->func) {
        now.func = d->func;
        glDepthFunc(0x0200u + d->func);
    }
    if (now.mask != d->mask) {
        now.mask = d->mask;
        glDepthMask(d->mask);
    }
    if (st_on != p->st) {
        st_on = p->st;
        (st_on ? glEnableVertexAttribArray : glDisableVertexAttribArray)(3);
    }
}

/* the picture's corner on the screen; bars: the screen shows past it */
static int at_x, at_y, at_w, at_h, bars;

void pg_back_place(int screen_w, int screen_h, int x, int y, int w, int h) {
    at_x = x, at_y = y, at_w = w, at_h = h;
    bars = x > 0 || y > 0 || w < screen_w || h < screen_h;
}

static void run(const PG_FRAME* f, const PG_BUF* b, const uint8_t* v, const uint8_t* ix, uint32_t* base, int* cleared) {
    size_t at = 0;
    while (at < b->n) {
        const PG_HEAD* h = (const PG_HEAD*)(b->p + at);
        at += h->size;
        switch (h->op) {
        case PG_TEXIMG:
        case PG_TEXSUB:
            tex_op((const PG_TEX*)h);
            break;
        case PG_PARAM: {
            const PG_PAR* o = (const PG_PAR*)h;
            TEX* t = tex_of(o->id);
            if (t == NULL) {
                break;
            }
            bind(0, t->name);
            activate(0);
            if (o->name == 0x2801) {
                t->min = o->value;
                min_apply(t);
            } else if (o->name != 0x8191) {
                glTexParameteri(0x0DE1, o->name, o->value);
            }
            break;
        }
        case PG_DELETE: {
            uint32_t id = ((const PG_PAR*)h)->id;
            if (id < ntx && tx[id].name != 0) {
                int i;
                for (i = 0; i < 3; i++) {
                    bound[i] = bound[i] == tx[id].name ? 0 : bound[i];
                }
                glDeleteTextures(1, &tx[id].name);
                memset(&tx[id], 0, sizeof tx[id]);
            }
            break;
        }
        case PG_CLEAR: {
            const PG_CLR* o = (const PG_CLR*)h;
            unsigned bits = o->bits;
            if (now.mask != 1) {
                now.mask = 1;
                glDepthMask(1);
            }
            glClearColor(o->c[0], o->c[1], o->c[2], o->c[3]);
            glClearDepthf(o->depth);
            /* the frame's first clears everything: a buffer left is one the Mali reads back into its tiles */
            glClear(*cleared ? bits : 0x4500);
            *cleared = 1;
            break;
        }
        case PG_VIEW: {
            const PG_VW* o = (const PG_VW*)h;
            glViewport(at_x, at_y, o->w, o->h_);
            memcpy(view, o->m, sizeof view);
            break;
        }
        case PG_DRAW: {
            const PG_DRW* d = (const PG_DRW*)h;
            draw(d);
            if (*base != d->base) {
                const uint8_t* q = v + (size_t)d->base * f->stride;
                *base = d->base;
                glVertexAttribPointer(0, 4, 0x1406, 0, (int)f->stride, q + f->off[0]);
                glVertexAttribPointer(1, 4, 0x1401, 1, (int)f->stride, q + f->off[1]);
                glVertexAttribPointer(2, 2, 0x1406, 0, (int)f->stride, q + f->off[2]);
                glVertexAttribPointer(3, 2, 0x1406, 0, (int)f->stride, q + (f->off[3] + 8 <= f->stride ? f->off[3] : f->off[2]));
            }
            glDrawElements(4, (int)d->count, 0x1403, ix + (size_t)d->first * 2);
            break;
        }
        }
    }
}

void pg_back_play(const PG_FRAME* f) {
    const uint8_t *v = f->verts.p, *ix = f->idx.p;
    uint32_t base = ~0u;
    int cleared = 0;
    if (bars) {
        /* the whole screen black every frame (each of the screen's buffers comes round with an old picture), then the
           picture's own clears inside its place */
        now.mask = 1;
        glDepthMask(1);
        glDisable(0x0C11);
        glClearColor(0, 0, 0, 1);
        glClearDepthf(1);
        glClear(0x4500);
        glScissor(at_x, at_y, at_w, at_h);
        glEnable(0x0C11);
    }
    run(f, &f->pre, NULL, NULL, &base, &cleared);
    if (use_vbo && f->idx.n > 0) {
        turn = (turn + 1) % 3;
        glBindBuffer(0x8892, bufs[turn]);
        glBufferData(0x8892, (long)f->verts.n, v, 0x88E0);
        glBindBuffer(0x8893, bufs[3 + turn]);
        glBufferData(0x8893, (long)f->idx.n, ix, 0x88E0);
        v = ix = NULL;
    }
    run(f, &f->ops, v, ix, &base, &cleared);
}

void pg_back_read(int w, int h, uint8_t* rgba) {
    glReadPixels(0, 0, w, h, 0x1908, 0x1401, rgba);
}

void pg_back_quit(void) {
    free(tx);
    tx = NULL, ntx = 0;
}
