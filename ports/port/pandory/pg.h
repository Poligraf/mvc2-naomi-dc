/*
 * pg.h  The fixed-function calls rd_gl1 makes, recorded a frame at a time (pg_front.c, no GL touched) and played with
 * OpenGL ES 2 (pg_back.c): on the Pandory DX in place of gl4es, whose cost was 60 to 90 us a draw. The recording is
 * plain data, so it can be played on another thread, or written to a file and played on a PC (tests/pgreplay).
 */
#ifndef PG_H
#define PG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t* p;
    size_t n, room;
} PG_BUF;

/* the ops: a header (op, bytes with it), then its words */
enum { PG_TEXIMG = 1, PG_TEXSUB, PG_PARAM, PG_DELETE, PG_CLEAR, PG_DRAW, PG_VIEW };
enum { PG_RGBA8, PG_RGB565, PG_RGBA4444, PG_RGBA5551 };

typedef struct { uint32_t op, size; } PG_HEAD;
typedef struct { PG_HEAD h; uint32_t id; int32_t level, x, y, w, h_, fmt, has; } PG_TEX;       /* texels after it */
typedef struct { PG_HEAD h; uint32_t id, name; int32_t value; } PG_PAR;
typedef struct { PG_HEAD h; uint32_t bits; float c[4], depth; } PG_CLR;
typedef struct { PG_HEAD h; int32_t w, h_; float m[4]; } PG_VW;     /* m: x scale, y scale, x and y offsets by w */
typedef struct {
    PG_HEAD h;
    uint32_t count, first, base;    /* indices, the first, and the vertex they count from */
    uint32_t key[2];                /* the shading: pg_front.c's unit_key a unit, the alpha test, the LOD bias */
    uint32_t tex[3], col[3];        /* 0 where the shading does not read them */
    uint16_t src, dst;              /* 0, 0: no blending */
    uint8_t blend, func, mask, pre; /* func: GL_NEVER + func; pre: the colour goes out times its alpha, and the alpha
                                       as 0 where the vertex's position is negated */
} PG_DRW;

typedef struct {
    PG_BUF pre, ops;                /* pre: the uploads to textures no earlier draw of the frame reads */
    PG_BUF verts, idx;
    uint32_t stride, off[4];        /* a vertex's position, colour, two texture coordinates */
    uint32_t draws_in, draws;       /* asked for, and left after merging */
} PG_FRAME;

/* the front: a GL by name for rd_gl1_init, the frame being recorded */
void* pg_proc(const char* name);
void pg_begin(PG_FRAME* f);         /* the calls from now on go into f, emptied */
void pg_end(void);                  /* its last draws written: before it is played */
extern int pg_merge;

/* the back, on the thread with the context */
int pg_back_init(void* (*proc)(const char*));
void pg_back_place(int screen_w, int screen_h, int x, int y, int w, int h);  /* the picture's place, black around it */
void pg_back_play(const PG_FRAME* f);
void pg_back_quit(void);
void pg_back_read(int w, int h, uint8_t* rgba);
extern int pg_back_programs;

/* keys: a unit's 20 bits */
#define PG_ON 1u
#define PG_FN_SHIFT 1               /* 0 replace, 1 modulate, 2 add, 3 interpolate */
#define PG_SRC_SHIFT 3              /* three of 2 bits: 0 texture, 1 constant, 2 primary, 3 previous */
#define PG_OP_SHIFT 9               /* three of 1: the source's alpha */
#define PG_AFN_SHIFT 12
#define PG_ASRC_SHIFT 14
#define PG_ATEST (1ull << 60)
#define PG_BIAS_SHIFT 61            /* 0, or -1, -2, -4 */
#define PG_PRE (1ull << 63)

#endif
