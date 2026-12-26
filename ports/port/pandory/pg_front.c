/* pg_front.c  rd_gl1's GL calls recorded (pg.h) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pg.h"
#include "naomi_host.h"

static PG_FRAME* f;
int pg_merge = 1;
static uint32_t frame_no = 1;

static void* room(PG_BUF* b, size_t n) {
    void* at;
    if (b->n + n > b->room) {
        size_t r = b->room ? b->room * 2 : 65536;
        uint8_t* p;
        while (r < b->n + n) {
            r *= 2;
        }
        p = realloc(b->p, r);
        if (p == NULL) {
            return NULL;
        }
        b->p = p, b->room = r;
    }
    at = b->p + b->n;
    b->n += n;
    return at;
}

/* ---- the state ---- */

#define UNITS 3
typedef struct {
    int on, mode;
    int rgb, rs[3], ro[3], alpha, as[3];
    uint32_t color, tex;
    float bias;
} UNIT;
static UNIT un[UNITS];
static int active_u, client_u, blend, atest, depth_mask = 1, dirty = 1;
static uint32_t bsrc = 1, bdst, depth_func = 1;
static float clear_c[4], clear_d = 1.0f, view_m[4];
static int view_w, view_h;
static const uint8_t *vp, *cp, *tp[UNITS];
static int vstride;
static uint32_t* used_in;           /* by texture: the frame whose draws last read it */
static uint32_t next_tex = 1, room_tex;
static uint64_t key;                /* the units' shading, while !dirty */
static uint32_t key_tex[UNITS], key_col[UNITS];
static int dst_alpha;               /* a blend read the picture's alpha: normal and additive ones are kept apart */

/* The draws since the last op of another kind. A draw goes into an earlier one of its state when nothing between them
   touches its place on the screen, so the picture is the same; each keeps its pieces (some triangles and their box) and
   the indices are put in the draws' order when the run ends. Normal and additive draws are one state: the colour
   goes out times its alpha, and an additive one's alpha as 0 (its vertices' positions negated: the vertex shader's sign). */
#define LOOK 32
#define PIECE_TRIS 8
typedef struct { float x0, y0, x1, y1; } BOX;
typedef struct { uint32_t first, count; int next; BOX b; } PIECE;
typedef struct { PG_DRW d; int head, tail; BOX b; } RUN;
static RUN* run_;
static PIECE* piece;
static int nrun, room_run, npiece, room_piece;
static PG_BUF raw;                  /* the run's indices as they came */
static uint32_t base, nv;           /* the vertex the indices count from; the vertices so far */

static int src_of(int e) {
    return e == 0x1702 ? 0 : e == 0x8576 ? 1 : e == 0x8577 ? 2 : 3;
}

static int fn_of(int e) {
    return e == 0x1E01 ? 0 : e == 0x2100 ? 1 : e == 0x0104 ? 2 : 3;
}

static uint64_t unit_key(const UNIT* u, int* tex, int* col) {
    static const int args[4] = { 1, 2, 2, 3 };
    int fn = fn_of(u->rgb), af = fn_of(u->alpha), i;
    uint64_t k = PG_ON | (uint64_t)fn << PG_FN_SHIFT | (uint64_t)af << PG_AFN_SHIFT;
    for (i = 0; i < args[fn]; i++) {
        int s = src_of(u->rs[i]);
        k |= (uint64_t)s << (PG_SRC_SHIFT + 2 * i) | (uint64_t)(u->ro[i] == 0x0302) << (PG_OP_SHIFT + i);
        *tex |= s == 0, *col |= s == 1;
    }
    for (i = 0; i < args[af]; i++) {
        int s = src_of(u->as[i]);
        k |= (uint64_t)s << (PG_ASRC_SHIFT + 2 * i);
        *tex |= s == 0, *col |= s == 1;
    }
    return k;
}

static void settle(void) {
    int i;
    key = atest ? PG_ATEST : 0;
    for (i = 0; i < UNITS; i++) {
        int t = 0, c = 0;
        if (un[i].on) {
            key |= unit_key(&un[i], &t, &c) << (20 * i);
        }
        key_tex[i] = t ? un[i].tex : 0;
        key_col[i] = c ? un[i].color : 0;
    }
    if (key_tex[0] != 0 && un[0].bias != 0.0f) {
        key |= (uint64_t)(un[0].bias == -1.0f ? 1 : un[0].bias == -2.0f ? 2 : 3) << PG_BIAS_SHIFT;
    }
    dirty = 0;
}

void pg_begin(PG_FRAME* g) {
    f = g;
    f->pre.n = f->ops.n = f->verts.n = f->idx.n = 0;
    f->stride = 0;
    f->draws = f->draws_in = 0;
    nrun = npiece = 0;
    raw.n = 0;
    base = nv = 0;
    frame_no++;
}

/* the run's draws written out */
static void run_end(void) {
    int i, p;
    PG_DRW* o;
    uint16_t* q;
    if (nrun > 0 && (o = room(&f->ops, (size_t)nrun * sizeof *o)) != NULL) {
        uint32_t at = (uint32_t)(f->idx.n / 2);
        if ((q = room(&f->idx, raw.n)) == NULL) {
            f->ops.n -= (size_t)nrun * sizeof *o;
        } else {
            for (i = 0; i < nrun; i++) {
                run_[i].d.first = at;
                for (p = run_[i].head; p >= 0; p = piece[p].next) {
                    memcpy(q, (uint16_t*)raw.p + piece[p].first, piece[p].count * 2);
                    q += piece[p].count, at += piece[p].count;
                }
                o[i] = run_[i].d;
            }
            f->draws += (uint32_t)nrun;
        }
    }
    nrun = npiece = 0;
    raw.n = 0;
}

void pg_end(void) {
    run_end();
}

/* ---- the calls ---- */

static void g_viewport(int x, int y, int w, int h) { (void)x, (void)y; view_w = w, view_h = h; }
static void g_clear_color(float r, float g, float b, float a) { clear_c[0] = r, clear_c[1] = g, clear_c[2] = b, clear_c[3] = a; }
static void g_clear_depth(double d) { clear_d = (float)d; }

static void g_clear(unsigned bits) {
    PG_CLR* o;
    run_end();
    o = room(&f->ops, sizeof *o);
    if (o != NULL) {
        o->h.op = PG_CLEAR, o->h.size = sizeof *o;
        o->bits = bits, o->depth = clear_d;
        memcpy(o->c, clear_c, sizeof o->c);
    }
}

static void enable(unsigned e, int on) {
    if (e == 0x0DE1) {
        if (active_u < UNITS && un[active_u].on != on) {
            un[active_u].on = on, dirty = 1;
        }
    } else if (e == 0x0BE2) {
        blend = on;
    } else if (e == 0x0BC0 && atest != on) {
        atest = on, dirty = 1;
    }
}
static void g_enable(unsigned e) { enable(e, 1); }
static void g_disable(unsigned e) { enable(e, 0); }
static void g_hint(unsigned a, unsigned b) { (void)a, (void)b; }
static void g_depth_func(unsigned e) { depth_func = e - 0x0200; }
static void g_depth_mask(unsigned char m) { depth_mask = m != 0; }
static void g_blend_func(unsigned s, unsigned d) { bsrc = s, bdst = d; dst_alpha |= s == 0x304 || s == 0x305 || d == 0x304 || d == 0x305; }
static void g_alpha_func(unsigned a, float b) { (void)a, (void)b; }      /* always GEQUAL 128 / 255 */
static void g_one(unsigned a) { (void)a; }
static int projecting;
static void g_matrix_mode(unsigned m) { projecting = m == 0x1701; }
static void g_load_identity(void) { }

static void g_load_matrix(const float* m) {
    PG_VW* o;
    if (!projecting) {
        return;
    }
    view_m[0] = m[0], view_m[1] = m[5], view_m[2] = m[12], view_m[3] = m[13];
    run_end();
    if ((o = room(&f->ops, sizeof *o)) != NULL) {
        o->h.op = PG_VIEW, o->h.size = sizeof *o, o->w = view_w, o->h_ = view_h;
        memcpy(o->m, view_m, sizeof o->m);
    }
}

static uint32_t error;

static void g_tex_env_i(unsigned t, unsigned p, int v) {
    UNIT* u = &un[active_u < UNITS ? active_u : 0];
    if (t != 0x2300 || active_u >= UNITS) {
        return;
    }
    dirty = 1;
    if (p == 0x2200) u->mode = v;
    else if (p == 0x8571) u->rgb = v;
    else if (p == 0x8572) u->alpha = v;
    else if (p >= 0x8580 && p < 0x8583) u->rs[p - 0x8580] = v;
    else if (p >= 0x8588 && p < 0x858B) u->as[p - 0x8588] = v;
    else if (p >= 0x8590 && p < 0x8593) u->ro[p - 0x8590] = v;
}

static void g_tex_env_f(unsigned t, unsigned p, float v) {
    if (t == 0x8500 && p == 0x8501 && active_u < UNITS && un[active_u].bias != v) {
        un[active_u].bias = v, dirty = 1;
    }
}

static void g_tex_env_fv(unsigned t, unsigned p, const float* c) {
    if (t == 0x2300 && p == 0x2201 && active_u < UNITS) {
        uint32_t v = 0;
        int i;
        for (i = 0; i < 4; i++) {
            v |= (uint32_t)(c[i] * 255.0f + 0.5f) << (8 * i);       /* R lowest */
        }
        if (un[active_u].color != v) {
            un[active_u].color = v, dirty = 1;
        }
    }
}

static void g_gen_textures(int n, unsigned* id) {
    for (; n > 0; n--) {
        *id++ = next_tex++;
    }
    if (next_tex > room_tex) {
        uint32_t r = next_tex * 2 + 1024;
        uint32_t* p = realloc(used_in, r * sizeof *p);
        if (p != NULL) {
            memset(p + room_tex, 0, (r - room_tex) * sizeof *p);
            used_in = p, room_tex = r;
        }
    }
}

/* where an op on texture id goes: before the frame's draws, if none of them has read it */
static PG_BUF* where(uint32_t id) {
    if (id < room_tex && used_in[id] != frame_no) {
        return &f->pre;
    }
    run_end();
    return &f->ops;
}

static void g_delete_textures(int n, const unsigned* id) {
    for (; n > 0; n--, id++) {
        PG_PAR* o = *id != 0 ? room(where(*id), sizeof *o) : NULL;
        if (o != NULL) {
            memset(o, 0, sizeof *o);
            o->h.op = PG_DELETE, o->h.size = sizeof *o, o->id = *id;
        }
    }
}

static void g_bind_texture(unsigned t, unsigned id) {
    (void)t;
    if (active_u < UNITS && un[active_u].tex != id) {
        un[active_u].tex = id, dirty = 1;
    }
}

/* the texels as ES 2 has them: the 16-bit forms GL packs from the low bit the other way round */
static void tex(int op, int level, int x, int y, int w, int h, unsigned format, unsigned type, const void* d) {
    uint32_t id = un[active_u].tex;
    int fmt = type == 0x1401 ? PG_RGBA8 : type == 0x8363 ? PG_RGB565 : type == 0x8365 ? PG_RGBA4444 : PG_RGBA5551;
    size_t n = (size_t)w * h, bytes = d == NULL ? 0 : n * (fmt == PG_RGBA8 ? 4 : 2), i;
    PG_TEX* o;
    (void)format;
    o = room(where(id), sizeof *o + ((bytes + 3) & ~(size_t)3));
    if (o == NULL) {
        return;
    }
    o->h.op = (uint32_t)op, o->h.size = (uint32_t)(sizeof *o + ((bytes + 3) & ~(size_t)3));
    o->id = id, o->level = level, o->x = x, o->y = y, o->w = w, o->h_ = h, o->fmt = fmt, o->has = d != NULL;
    if (d == NULL) {
        return;
    }
    if (fmt == PG_RGBA8 || fmt == PG_RGB565) {
        memcpy(o + 1, d, bytes);
    } else {
        const uint16_t* s = d;
        uint16_t* q = (uint16_t*)(o + 1);
        for (i = 0; i < n; i++) {
            unsigned v = s[i];
            q[i] = (uint16_t)(fmt == PG_RGBA4444
                ? (v & 15) << 12 | (v & 0xF0) << 4 | (v >> 4 & 0xF0) | v >> 12
                : (v & 31) << 11 | (v >> 5 & 31) << 6 | (v >> 10 & 31) << 1 | v >> 15);
        }
    }
}

static void g_tex_image(unsigned t, int level, int in, int w, int h, int b, unsigned format, unsigned type, const void* d) {
    (void)t, (void)in, (void)b;
    tex(PG_TEXIMG, level, 0, 0, w, h, format, type, d);
}
static void g_tex_sub(unsigned t, int level, int x, int y, int w, int h, unsigned format, unsigned type, const void* d) {
    (void)t;
    tex(PG_TEXSUB, level, x, y, w, h, format, type, d);
}

static void g_tex_param(unsigned t, unsigned p, int v) {
    PG_PAR* o;
    (void)t;
    if (p == 0x813D) {
        return;         /* MAX_LEVEL: the back looks at the levels sent */
    }
    if ((o = room(where(un[active_u].tex), sizeof *o)) != NULL) {
        o->h.op = PG_PARAM, o->h.size = sizeof *o, o->id = un[active_u].tex, o->name = p, o->value = v;
    }
}

static void g_two(unsigned a, int b) { (void)a, (void)b; }
static void g_active(unsigned u) { active_u = (int)(u - 0x84C0); }
static void g_client_active(unsigned u) { client_u = (int)(u - 0x84C0); }
static void g_vertex(int n, unsigned t, int s, const void* p) { (void)n, (void)t; vp = p, vstride = s; }
static void g_color(int n, unsigned t, int s, const void* p) { (void)n, (void)t, (void)s; cp = p; }
static void g_texcoord(int n, unsigned t, int s, const void* p) {
    (void)n, (void)t, (void)s;
    if (client_u < UNITS) {
        tp[client_u] = p;
    }
}

static int apart(const BOX* a, const BOX* b) {
    return a->x1 <= b->x0 || a->x0 >= b->x1 || a->y1 <= b->y0 || a->y0 >= b->y1;
}

static void widen(BOX* a, const BOX* b) {
    a->x0 = b->x0 < a->x0 ? b->x0 : a->x0, a->y0 = b->y0 < a->y0 ? b->y0 : a->y0;
    a->x1 = b->x1 > a->x1 ? b->x1 : a->x1, a->y1 = b->y1 > a->y1 ? b->y1 : a->y1;
}

static int grow_to(void** p, int* have, int want, size_t size) {
    if (want > *have) {
        int n = want * 2 + 256;
        void* q = realloc(*p, (size_t)n * size);
        if (q == NULL) {
            return 0;
        }
        *p = q, *have = n;
    }
    return 1;
}

static int same_state(const PG_DRW* a, const PG_DRW* b) {
    return memcmp(a->key, b->key, sizeof *a - offsetof(PG_DRW, key)) == 0;
}

/* none of the pieces from `from` on touches any of draw r's */
static int clear_of(const RUN* r, const BOX* all, int from, int to) {
    int p, i;
    if (apart(&r->b, all)) {
        return 1;
    }
    for (p = r->head; p >= 0; p = piece[p].next) {
        if (!apart(&piece[p].b, all)) {
            for (i = from; i < to; i++) {
                if (!apart(&piece[p].b, &piece[i].b)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* a draw of the vertices lo to hi; indices s, or in order from lo */
static void draw(int count, uint32_t lo, uint32_t hi, const uint16_t* s) {
    uint32_t n = hi - lo + 1, shift, k;
    uint8_t* v;
    uint16_t* ix;
    size_t first;
    PG_DRW d;
    BOX all = { 1e30f, 1e30f, -1e30f, -1e30f };
    int add, i, p0, np, r, hit = -1;
    f->draws_in++;
    if (f->stride == 0) {
        f->stride = (uint32_t)vstride;
        f->off[0] = 0, f->off[1] = (uint32_t)(cp - vp), f->off[2] = (uint32_t)(tp[0] - vp), f->off[3] = (uint32_t)(tp[2] - vp);
    }
    if (nv + n - base > 65535) {
        run_end();
        base = nv;
    }
    first = raw.n / 2;
    np = (count / 3 + PIECE_TRIS - 1) / PIECE_TRIS;
    if (!grow_to((void**)&piece, &room_piece, npiece + np, sizeof *piece) ||
        !grow_to((void**)&run_, &room_run, nrun + 1, sizeof *run_) ||
        (v = room(&f->verts, (size_t)n * f->stride)) == NULL) {
        return;
    }
    if ((ix = room(&raw, (size_t)count * 2)) == NULL) {
        f->verts.n -= (size_t)n * f->stride;
        return;
    }
    if (vstride == (int)f->stride) {
        memcpy(v, vp + (size_t)lo * vstride, (size_t)n * vstride);
    } else {
        /* a picture's whole vertices in a frame of short ones, or the other way */
        size_t m = vstride < (int)f->stride ? (size_t)vstride : f->stride;
        for (k = 0; k < n; k++) {
            memcpy(v + k * f->stride, vp + (size_t)(lo + k) * vstride, m);
        }
    }
    shift = nv - base - lo;
    nv += n;
    if (dirty) {
        settle();
    }
    memset(&d, 0, sizeof d);
    d.h.op = PG_DRAW, d.h.size = sizeof d;
    d.count = (uint32_t)count, d.base = base;
    d.key[0] = (uint32_t)key, d.key[1] = (uint32_t)(key >> 32);
    for (i = 0; i < UNITS; i++) {
        d.tex[i] = key_tex[i], d.col[i] = key_col[i];
        if (key_tex[i] < room_tex) {
            used_in[key_tex[i]] = frame_no;
        }
    }
    d.func = (uint8_t)depth_func, d.mask = (uint8_t)depth_mask;
    d.blend = (uint8_t)blend, d.src = (uint16_t)(blend ? bsrc : 0), d.dst = (uint16_t)(blend ? bdst : 0);
    add = blend && bsrc == 0x302 && bdst == 1;
    if (pg_merge && !dst_alpha && (add || (blend && bsrc == 0x302 && bdst == 0x303))) {
        d.src = 1, d.dst = 0x303, d.pre = 1;
        for (k = 0; add && k < n; k++) {
            uint32_t* w = (uint32_t*)(v + k * f->stride);
            w[0] ^= 0x80000000u, w[1] ^= 0x80000000u, w[2] ^= 0x80000000u, w[3] ^= 0x80000000u;
        }
    }
    /* the pieces, each with its box */
    p0 = npiece;
    for (i = 0; i < count; npiece++) {
        PIECE* p = &piece[npiece];
        int e = i + PIECE_TRIS * 3 < count ? i + PIECE_TRIS * 3 : count;
        BOX b = { 1e30f, 1e30f, -1e30f, -1e30f };
        p->first = (uint32_t)(first + i), p->count = (uint32_t)(e - i), p->next = npiece + 1;
        for (; i < e; i++) {
            uint32_t at = s != NULL ? s[i] : lo + (uint32_t)i;
            const float* g = (const float*)(vp + (size_t)at * vstride);
            float x = g[0], y = g[1];
            ix[i] = (uint16_t)(at + shift);
            if (g[3] != 1.0f) {
                float q = 1.0f / g[3];
                x *= q, y *= q;
            }
            /* a corner that is no number is anywhere */
            b.x0 = x >= b.x0 ? b.x0 : x == x ? x : -1e30f, b.x1 = x <= b.x1 ? b.x1 : x == x ? x : 1e30f;
            b.y0 = y >= b.y0 ? b.y0 : y == y ? y : -1e30f, b.y1 = y <= b.y1 ? b.y1 : y == y ? y : 1e30f;
        }
        p->b = b;
        widen(&all, &b);
    }
    piece[npiece - 1].next = -1;
    for (r = nrun - 1; r >= 0 && r >= nrun - (pg_merge ? LOOK : 0); r--) {
        if (same_state(&run_[r].d, &d)) {
            hit = r;
            break;
        }
        if (!clear_of(&run_[r], &all, p0, npiece)) {
            break;
        }
    }
    if (hit >= 0) {
        RUN* o = &run_[hit];
        o->d.count += (uint32_t)count;
        piece[o->tail].next = p0;
        o->tail = npiece - 1;
        widen(&o->b, &all);
    } else {
        RUN* o = &run_[nrun++];
        o->d = d, o->head = p0, o->tail = npiece - 1, o->b = all;
    }
}

static void g_draw_arrays(unsigned mode, int first, int count) {
    (void)mode;
    if (count > 0) {
        draw(count, (uint32_t)first, (uint32_t)(first + count - 1), NULL);
    }
}

static void g_draw_elements(unsigned mode, int count, unsigned type, const void* p) {
    const uint16_t* s = p;
    uint32_t lo = 65535, hi = 0;
    int i;
    (void)mode, (void)type;
    if (count <= 0) {
        return;
    }
    for (i = 0; i < count; i++) {
        uint32_t v = s[i];
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
    draw(count, lo, hi, s);
}

static void g_read_pixels(int x, int y, int w, int h, unsigned a, unsigned b, void* p) {
    (void)x, (void)y, (void)a, (void)b;
    memset(p, 0, (size_t)w * h * 4);
}

static void g_get_integer(unsigned e, int* v) {
    *v = e == 0x84E2 ? UNITS : e == 0x0D56 ? 24 : e == 0x0D33 ? 4096 : e == 0x0D55 ? 8 : 0;
}

static const unsigned char* g_get_string(unsigned e) {
    return (const unsigned char*)(e == 0x1F03 ? "" : e == 0x1F02 ? "1.4 recorded" : "Pandory DX, ES 2");
}

static unsigned g_get_error(void) { unsigned e = error; error = 0; return e; }

void* pg_proc(const char* name) {
    static const struct { const char* name; void* fn; } t[] = {
        { "glViewport", (void*)g_viewport }, { "glClearColor", (void*)g_clear_color }, { "glClearDepth", (void*)g_clear_depth },
        { "glClear", (void*)g_clear }, { "glEnable", (void*)g_enable }, { "glDisable", (void*)g_disable }, { "glHint", (void*)g_hint },
        { "glDepthFunc", (void*)g_depth_func }, { "glDepthMask", (void*)g_depth_mask }, { "glBlendFunc", (void*)g_blend_func },
        { "glAlphaFunc", (void*)g_alpha_func }, { "glShadeModel", (void*)g_one }, { "glMatrixMode", (void*)g_matrix_mode },
        { "glLoadIdentity", (void*)g_load_identity }, { "glLoadMatrixf", (void*)g_load_matrix }, { "glTexEnvi", (void*)g_tex_env_i },
        { "glTexEnvf", (void*)g_tex_env_f }, { "glTexEnvfv", (void*)g_tex_env_fv }, { "glGenTextures", (void*)g_gen_textures },
        { "glDeleteTextures", (void*)g_delete_textures }, { "glBindTexture", (void*)g_bind_texture }, { "glTexImage2D", (void*)g_tex_image },
        { "glTexSubImage2D", (void*)g_tex_sub }, { "glTexParameteri", (void*)g_tex_param }, { "glPixelStorei", (void*)g_two },
        { "glActiveTexture", (void*)g_active }, { "glClientActiveTexture", (void*)g_client_active }, { "glEnableClientState", (void*)g_one },
        { "glDisableClientState", (void*)g_one }, { "glVertexPointer", (void*)g_vertex }, { "glColorPointer", (void*)g_color },
        { "glTexCoordPointer", (void*)g_texcoord }, { "glDrawArrays", (void*)g_draw_arrays }, { "glDrawElements", (void*)g_draw_elements },
        { "glReadPixels", (void*)g_read_pixels }, { "glGetIntegerv", (void*)g_get_integer }, { "glGetString", (void*)g_get_string },
        { "glGetError", (void*)g_get_error },
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) {
        if (strcmp(t[i].name, name) == 0) {
            return t[i].fn;
        }
    }
    return NULL;
}
