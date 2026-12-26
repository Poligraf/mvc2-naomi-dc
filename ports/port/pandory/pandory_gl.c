/*
 * pandory_gl.c  The picture on the Pandory DX, in the place of upstream's mister_pinedra.c: the same mister_gl_* calls.
 *
 * rd_gl1 (the MiSTer's renderer) puts the frame's lists in order and makes OpenGL 1.x calls, which pg_front.c records;
 * pg_back.c plays the recording with OpenGL ES 2 on the Mali-400, in a window SDL 2.0.7 opens. Three threads, a frame
 * apart: the game makes a frame, "mvc2-gl" makes the one before into a recording, "mvc2-show" plays the one before that,
 * swaps, and waits for the panel's refresh through DRM_IOCTL_WAIT_VBLANK (the box's SDL presents without waiting), so
 * the loop is paced by the display, 59.5 Hz, and the sound follows what is shown (mister_audio.c's frame_rate). The
 * window, the GL and its context belong to "mvc2-show" all their life (a context handed on or released blanks the
 * screen on this box: playbook 6.2).
 *
 * MVC2_PIPE=0: all on the game's thread. MVC2_SHOW=0: made and played on one thread. MVC2_GL=null: recorded, not played
 * (a test with no GPU). MVC2_TRACE=file, from frame MVC2_TRACE_FROM: the recordings written for tests/pgreplay.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/ioctl.h>

#include <SDL.h>

#include "mister_front.h"
#include "naomi_host.h"
#include "rd.h"
#include "rd_gl1.h"
#include "../nl/nl_port.h"
#include "pandory_scale.h"
#include "pg.h"

static SDL_Window* window;
static SDL_GLContext context;
static int opened, null_gl, vsynced;
static int drm = -1;

/* ---- the display's refresh (DRM_IOCTL_WAIT_VBLANK needs no DRM master, so it works beside SDL) ---- */

typedef union {                     /* union drm_wait_vblank */
    struct {
        unsigned type, sequence;
        unsigned long signal;
    } request;
    struct {
        unsigned type, sequence;
        long sec, usec;
    } reply;
} VBL;

static int vblank(unsigned ahead, uint64_t* at_us) {
    VBL v;
    int r;
    if (drm < 0) {
        return 0;
    }
    do {
        memset(&v, 0, sizeof v);
        v.request.type = 1;         /* relative */
        v.request.sequence = ahead;
        r = ioctl(drm, _IOWR('d', 0x3a, VBL), &v);
    } while (r < 0 && (errno == EINTR || errno == EAGAIN));
    if (r < 0) {
        host_log("gl: waiting for the refresh failed (%s): the clock paces", strerror(errno));
        close(drm);
        drm = -1;
        vsynced = 0;
        return 0;
    }
    if (at_us != NULL) {
        *at_us = (uint64_t)v.reply.sec * 1000000u + (uint64_t)v.reply.usec;    /* CLOCK_MONOTONIC */
    }
    return 1;
}

static uint32_t refresh_us = 16800;

/* the panel's refresh measured over 12 vblanks; 1 when it is a sane one and waits work */
static int vblank_open(void) {
    uint64_t t0, t1, now;
    double ms;
    const char* e = getenv("MVC2_VBLANK");
    if (e != NULL && atoi(e) == 0) {
        host_log("gl: MVC2_VBLANK=0, the clock paces");
        return 0;
    }
    drm = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (drm < 0) {
        host_log("gl: /dev/dri/card0: %s, the clock paces", strerror(errno));
        return 0;
    }
    if (!vblank(1, &t0) || !vblank(12, &t1)) {
        return 0;
    }
    now = mister_us();
    ms = (double)(t1 - t0) / 12000.0;
    if (ms < 15.0 || ms > 18.5 || now < t1 || now - t1 > 50000u) {
        host_log("gl: the refresh looks like %.3f ms, seen %lld us late: not used, the clock paces", ms,
                 (long long)(now - t1));
        close(drm);
        drm = -1;
        return 0;
    }
    refresh_us = (uint32_t)(ms * 1000.0 + 0.5);
    host_log("gl: the display refreshes at %.3f Hz, the game follows it", 1000.0 / ms);
    return 1;
}

/* ---- the window and the GL ---- */

static void* es_proc(const char* name) {
    return SDL_GL_GetProcAddress(name);
}

static void close_gl(void) {
    if (opened) {
        pg_back_quit();
        opened = 0;
    }
    if (context != NULL) {
        SDL_GL_DeleteContext(context);
        context = NULL;
    }
    if (window != NULL) {
        SDL_DestroyWindow(window);
        window = NULL;
    }
    if (drm >= 0) {
        close(drm);
        drm = -1;
    }
}

static PANDORY_PLACE place = { 0, 0, RD_WIDTH, RD_HEIGHT, PLACE_WHOLE, 1, 0 };

/* the window and the GL, on the thread that plays */
static int open_gl(void) {
    int w = RD_WIDTH, h = RD_HEIGHT;
    unsigned flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN;
#ifdef PG_TEST
    if (getenv("PG_WIN") != NULL && sscanf(getenv("PG_WIN"), "%dx%d", &w, &h) == 2) {
        flags = SDL_WINDOW_OPENGL;      /* tests/pgreplay/scale.c: a window of the size asked for */
    }
#endif
    if (getenv("MVC2_GL") != NULL && strcmp(getenv("MVC2_GL"), "null") == 0) {
        null_gl = 1;
#ifdef PG_TEST
        vsynced = getenv("PACE") != NULL;
#endif
        host_log("gl: null (recorded, nothing drawn or shown)");
        return 1;
    }
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        host_log("gl: SDL_INIT_VIDEO: %s", SDL_GetError());
        return 0;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("Marvel vs. Capcom 2", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, w, h, flags);
    if (window == NULL) {
        host_log("gl: no window: %s", SDL_GetError());
        return 0;
    }
    context = SDL_GL_CreateContext(window);
    if (context == NULL || SDL_GL_MakeCurrent(window, context) != 0) {
        host_log("gl: no GLES2 context: %s", SDL_GetError());
        close_gl();
        return 0;
    }
    SDL_GL_SetSwapInterval(0);      /* the box's SDL ignores it; the refresh is waited for below */
    SDL_GL_GetDrawableSize(window, &w, &h);
    host_log("gl: window %dx%d, %s", w, h, SDL_GetCurrentVideoDriver());
    if (!pg_back_init(es_proc)) {
        close_gl();
        return 0;
    }
    place = pandory_place(w, h, RD_WIDTH, RD_HEIGHT, getenv("MVC2_SCALE"));
    pg_back_place(w, h, place.x, place.y, place.w, place.h);
    {
        char how[32] = "stretch";
        if (place.how == PLACE_WHOLE) {
            snprintf(how, sizeof how, "integer %dx", place.times);
        } else if (place.how == PLACE_FIT) {
            snprintf(how, sizeof how, "fit %.2fx", (double)place.h / RD_HEIGHT);
        }
        host_log("display: %dx%d, game %dx%d, %s (%dx%d)%s", w, h, RD_WIDTH, RD_HEIGHT, how, place.w, place.h,
                 place.small ? "; not supported: the screen is smaller than the picture" : "");
    }
    opened = 1;
    vsynced = vblank_open();
    return 1;
}

/* This thread off CPU 0, which has all the interrupts (USB alone 10000 a second) and the Mali's kernel work: a thread
   there is held up by them, and one of ours at a real-time priority holds the picture's own work up. MVC2_CPU0=1: anywhere. */
void pandory_off_cpu0(void) {
    const char* e = getenv("MVC2_CPU0");
    long c, n = sysconf(_SC_NPROCESSORS_ONLN);
    cpu_set_t set;
    if (n < 4 || (e != NULL && atoi(e) != 0)) {
        return;
    }
    CPU_ZERO(&set);
    for (c = 1; c < n && c < CPU_SETSIZE; c++) {
        CPU_SET(c, &set);
    }
    pthread_setaffinity_np(pthread_self(), sizeof set, &set);
}

/* real-time, under the game's 10 and over the sound's 5: a wake-up late by an ordinary task's turn is a refresh lost */
static void ahead(int priority) {
    struct sched_param sp;
    sp.sched_priority = priority;
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
}

static void pin(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof set, &set) != 0) {
        host_log("gl: no CPU %d for the thread", cpu);
    }
}

/* ---- the recordings: made on one thread, played and shown on another ---- */

static PG_FRAME slots[2];
static int making;                  /* the slot being recorded */
static int apart;                   /* "mvc2-show" plays */
static pthread_t shower;
static pthread_mutex_t slock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t schanged = PTHREAD_COND_INITIALIZER;
static int queued = -1, playing = -1, show_state, show_quit;
static unsigned shown_n;            /* the pictures shown, and when the last one's refresh came */
static uint64_t shown_at;
static FILE* trace;
static unsigned trace_from, recorded;

/* a frame as the trace has it: before trace_from, its textures alone */
static void trace_buf(const PG_BUF* b, int all) {
    uint32_t n = 0;
    size_t at;
    for (at = 0; at < b->n; at += ((const PG_HEAD*)(b->p + at))->size) {
        const PG_HEAD* h = (const PG_HEAD*)(b->p + at);
        n += all || h->op <= PG_DELETE ? h->size : 0;
    }
    fwrite(&n, 4, 1, trace);
    for (at = 0; at < b->n; at += ((const PG_HEAD*)(b->p + at))->size) {
        const PG_HEAD* h = (const PG_HEAD*)(b->p + at);
        if (all || h->op <= PG_DELETE) {
            fwrite(h, h->size, 1, trace);
        }
    }
}

static void trace_frame(const PG_FRAME* f) {
    int all = recorded >= trace_from;
    uint32_t v[9] = { 0x31474750u, recorded, f->stride, f->off[0], f->off[1], f->off[2], f->off[3],
                      all ? (uint32_t)f->verts.n : 0, all ? (uint32_t)f->idx.n : 0 };
    fwrite(v, sizeof v, 1, trace);
    trace_buf(&f->pre, all);
    trace_buf(&f->ops, all);
    fwrite(f->verts.p, v[7], 1, trace);
    fwrite(f->idx.p, v[8], 1, trace);
}

#ifdef PG_TEST
void pg_test_play(const PG_FRAME* f);       /* tests/pgreplay/threads.c: reads all of it */
void pg_test_build(void);
void pg_test_shown(int w, int h);              /* tests/pgreplay/scale.c: before the swap */
#endif

static void play(const PG_FRAME* f) {
    static uint64_t play_sum, swap_sum, wait_sum, worst, worst_play, worst_swap, before;
    static unsigned n, in, out, lost;
    uint64_t t[4];
    if (null_gl) {
#ifdef PG_TEST
        pg_test_play(f);
#endif
        return;
    }
    t[0] = mister_us();
    pg_back_play(f);
#ifdef PG_TEST
    {
        int w, h;
        SDL_GL_GetDrawableSize(window, &w, &h);
        pg_test_shown(w, h);
    }
#endif
    t[1] = mister_us();
    SDL_GL_SwapWindow(window);
    t[2] = mister_us();
    if (vsynced) {
        vblank(1, NULL);
    }
    t[3] = mister_us();
    play_sum += t[1] - t[0], swap_sum += t[2] - t[1], wait_sum += t[3] - t[2];
    worst = t[2] - t[0] > worst ? t[2] - t[0] : worst;
    worst_play = t[1] - t[0] > worst_play ? t[1] - t[0] : worst_play;
    worst_swap = t[2] - t[1] > worst_swap ? t[2] - t[1] : worst_swap;
    lost += before != 0 && t[3] - before < 1000000 ? (unsigned)((t[3] - before + refresh_us / 2) / refresh_us) - 1 : 0;
    before = t[3];
    in += f->draws_in, out += f->draws;
    if (++n == 300) {
        host_log("show: play %.2f (%.2f) swap %.2f (%.2f) together at worst %.2f, refresh wait %.2f ms, %u draws of %u asked, a "
                 "frame; %u refreshes lost of 300; %d programs", play_sum / 300e3, worst_play / 1e3, swap_sum / 300e3,
                 worst_swap / 1e3, worst / 1e3, wait_sum / 300e3, out / 300, in / 300, lost, pg_back_programs);
        play_sum = swap_sum = wait_sum = worst = worst_play = worst_swap = 0, n = in = out = lost = 0;
    }
}

static void* show_main(void* arg) {
    int ok, k;
    (void)arg;
    pthread_setname_np(pthread_self(), "mvc2-show");
    pandory_off_cpu0();
    ok = open_gl();
    if (ok && !null_gl) {
        ahead(8);
    }
    pthread_mutex_lock(&slock);
    show_state = ok ? 1 : -1;
    pthread_cond_broadcast(&schanged);
    while (ok) {
        while (queued < 0 && !show_quit) {
            pthread_cond_wait(&schanged, &slock);
        }
        if (queued < 0) {
            break;
        }
        k = playing = queued;
        queued = -1;
        pthread_cond_broadcast(&schanged);
        pthread_mutex_unlock(&slock);
        play(&slots[k]);
        pthread_mutex_lock(&slock);
        playing = -1;
        shown_n++;
        shown_at = mister_us();
        pthread_cond_broadcast(&schanged);
    }
    pthread_mutex_unlock(&slock);
    if (ok) {
        close_gl();
    }
    return NULL;
}

/* the frame recorded is played (or handed to be), and the next one's slot taken */
static void submit(void) {
    int k = making;
    pg_end();
    if (trace != NULL) {
        trace_frame(&slots[k]);
    }
    recorded++;
    if (!apart) {
        play(&slots[k]);
    } else {
        pthread_mutex_lock(&slock);
        while (queued >= 0) {
            pthread_cond_wait(&schanged, &slock);
        }
        queued = k;
        pthread_cond_broadcast(&schanged);
        making = !k;
        while (playing == making || queued == making) {
            pthread_cond_wait(&schanged, &slock);
        }
        pthread_mutex_unlock(&slock);
    }
    pg_begin(&slots[making]);
}

/* the GL opened, on a thread of its own or this one, and rd_gl1 on the recorder */
static int open_all(void) {
    const char* words = getenv("MVC2_GL1");
    const char* e = getenv("MVC2_SHOW");
    int ok;
    apart = e == NULL || atoi(e) != 0;
    if (apart && pthread_create(&shower, NULL, show_main, NULL) == 0) {
        pthread_mutex_lock(&slock);
        while (show_state == 0) {
            pthread_cond_wait(&schanged, &slock);
        }
        ok = show_state > 0;
        pthread_mutex_unlock(&slock);
        if (!ok) {
            pthread_join(shower, NULL);
        }
    } else {
        apart = 0;
        ok = open_gl();
    }
    if (!ok) {
        return 0;
    }
    if (getenv("MVC2_TRACE") != NULL) {
        trace = fopen(getenv("MVC2_TRACE"), "wb");
        trace_from = getenv("MVC2_TRACE_FROM") != NULL ? (unsigned)atoi(getenv("MVC2_TRACE_FROM")) : 0;
    }
    pg_merge = getenv("MVC2_MERGE") == NULL || atoi(getenv("MVC2_MERGE")) != 0;
    /* RGBA8 textures, sprite tiles pooled, the opaque list nearest first so the GPU skips what it hides */
    rd_gl1_options(words != NULL ? words : "less pool");
    rd_gl1_size(place.w, place.h);
    making = 0;
    pg_begin(&slots[0]);
    if (!rd_gl1_init(pg_proc)) {
        host_log("gl: rd_gl1 could not start");
        return 0;
    }
    host_log("gl: recorded%s", apart ? ", played on a thread of its own" : " and played on one thread");
    return 1;
}

static void close_all(void) {
    rd_gl1_quit();
    if (apart) {
        pthread_mutex_lock(&slock);
        show_quit = 1;
        pthread_cond_broadcast(&schanged);
        pthread_mutex_unlock(&slock);
        pthread_join(shower, NULL);
        apart = 0;
    } else {
        close_gl();
    }
    if (trace != NULL) {
        fclose(trace);
        trace = NULL;
    }
}

/* ---- the drawing thread (upstream's piped design) ---- */

static int piped;
static pthread_t thread;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int state;                   /* the thread's open: 0 not yet, 1 done, -1 failed */
static int has_work, reading, quit;
static struct {
    RD_FRAME* f;
    const uint32_t* shown;          /* or a whole picture (the test menu's) */
    unsigned frame;
} work;
static RD_FRAME* frames[2];
static uint64_t game_from;          /* when the game frame began */
static uint32_t game_took[128], game_n;
static unsigned handed_n;           /* the pictures handed on, shown or to be */

/* what the drawing reads but the game changes, as it was at the hand-off */
static uint32_t palette[1024], palette_serial;
static int have_palette;
static RD_FOG fog;
static RD_TEXTURE texs[NL_MAX_TEX]; /* a state's texture, at one place a texture whatever the frame */
static unsigned texs_frame[NL_MAX_TEX];

static RD_GL1_STATS last_stats;
static RD_GL1_MEMORY last_memory;
static uint32_t last_draw_us;
void (*mister_gl_drawn)(unsigned frame);

/* MVC2_LISTS=file: the frames from MVC2_TRACE_FROM on as rd_gl1 gets them, every 50th, for tests/pgreplay/lists.c */
static void lists_out(const RD_FRAME* f) {
    static FILE* o;
    static unsigned n;
    static int tried;
    static uint8_t had[NL_MAX_TEX];
    int32_t h[5] = { 0x3154534C, f->ntris[0], f->ntris[1], f->ntris[2], f->nstates };
    int i, l;
    if (!tried) {
        tried = 1;
        o = getenv("MVC2_LISTS") != NULL ? fopen(getenv("MVC2_LISTS"), "wb") : NULL;
    }
    if (o == NULL || n++ < (getenv("MVC2_TRACE_FROM") ? (unsigned)atoi(getenv("MVC2_TRACE_FROM")) : 0) || n % 50 != 0) {
        return;
    }
    memset(had, 0, sizeof had);
    fwrite(h, sizeof h, 1, o);
    fwrite(f->background, sizeof f->background, 1, o);
    fwrite(palette, sizeof palette, 1, o);
    fwrite(&fog, sizeof fog, 1, o);
    for (l = 0; l < RD_LISTS; l++) {
        fwrite(f->tris[l], sizeof(RD_TRI), (size_t)f->ntris[l], o);
    }
    for (i = 0; i < f->nstates; i++) {
        RD_STATE s = f->states[i];
        const RD_TEXTURE* t = s.tex;
        int32_t k = t != NULL ? (int32_t)(t - texs) : -1, m[7];
        fwrite(&k, 4, 1, o);
        fwrite(&s, offsetof(RD_STATE, tex), 1, o);
        fwrite(&s.palette, 2, 1, o);
        if (k >= 0 && !had[k]) {
            size_t b = t->format >= RD_PAL4 ? 1 : 2;
            had[k] = 1;
            m[0] = t->width, m[1] = t->height, m[2] = t->format, m[3] = (int32_t)t->serial, m[4] = t->levels, m[5] = t->corner;
            m[6] = t->texels != NULL;
            fwrite(m, sizeof m, 1, o);
            if (t->texels != NULL) {
                fwrite(t->texels, b, (size_t)t->width * t->height, o);
            }
            for (l = 1; l <= t->levels; l++) {
                fwrite(t->mip[l], b, (size_t)(t->width >> l) * (t->height >> l), o);
            }
        }
    }
    fflush(o);
}

static void* render_main(void* arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "mvc2-gl");
    if (getenv("MVC2_GL_CPU") != NULL) {
        pin(atoi(getenv("MVC2_GL_CPU")));
    } else {
        pandory_off_cpu0();
    }
    ahead(7);
    {
        int ok = open_all();
        pthread_mutex_lock(&lock);
        state = ok ? 1 : -1;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
        if (!ok) {
            return NULL;
        }
    }
    for (;;) {
        RD_FRAME* f;
        unsigned frame;
        uint64_t t0;
        pthread_mutex_lock(&lock);
        while (!has_work && !quit) {
            pthread_cond_wait(&changed, &lock);
        }
        if (!has_work) {
            pthread_mutex_unlock(&lock);
            break;
        }
        f = work.f, frame = work.frame;
        has_work = 0;
        reading = 1;
        if (f == NULL) {
            pthread_mutex_unlock(&lock);
            rd_gl1_show(work.shown);
            pthread_mutex_lock(&lock);
            reading = 0;
            pthread_cond_broadcast(&changed);
            pthread_mutex_unlock(&lock);
            submit();
            continue;
        }
        t0 = mister_us();
        pthread_mutex_unlock(&lock);
        lists_out(f);
        rd_gl1_draw_frame(f, palette, &fog);
#ifdef PG_TEST
        pg_test_build();
#endif
        pthread_mutex_lock(&lock);
        last_stats = rd_gl1_stats;
        last_draw_us = (uint32_t)(mister_us() - t0);
        if (frame % 60 == 0) {
            rd_gl1_memory(&last_memory);
        }
        reading = 0;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
        if (mister_gl_drawn != NULL) {
            mister_gl_drawn(frame);
        }
        submit();
    }
    close_all();
    return NULL;
}

static int open_piped(void) {
    frames[0] = rd_frame;
    frames[1] = calloc(1, sizeof *frames[1]);
    if (frames[1] == NULL || pthread_create(&thread, NULL, render_main, NULL) != 0) {
        free(frames[1]);
        return -1;
    }
    pthread_mutex_lock(&lock);
    while (state == 0) {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);
    if (state < 0) {
        pthread_join(thread, NULL);
        free(frames[1]);
        return 0;
    }
    piped = 1;
    nl_tex_fresh = 1;
    host_log("gl: drawn on a thread of its own while the game makes the next frame");
    return 1;
}

int mister_gl_init(void) {
    const char* p = getenv("MVC2_PIPE");
    if (p == NULL || atoi(p) != 0) {
        int r = open_piped();
        if (r >= 0) {
            return r;
        }
    }
    return open_all();
}

int mister_gl_piped(void) {
    return piped;
}

/* the frame's states' textures, the palette and the fog as they are now, for the drawing to read */
static void take(RD_FRAME* f, unsigned frame) {
    int i;
    for (i = 0; i < f->nstates; i++) {
        RD_STATE* s = &f->states[i];
        size_t k;
        if (s->tex == NULL) {
            continue;
        }
        k = (size_t)((const NL_TEX*)s->tex - nl_tex);
        if (k >= NL_MAX_TEX) {
            continue;
        }
        if (texs_frame[k] != frame) {
            texs[k] = nl_tex[k].tex;
            texs_frame[k] = frame;
        }
        s->tex = &texs[k];
    }
    if (!have_palette || palette_serial != rd_palette_serial) {
        memcpy(palette, rd_palette, sizeof palette);
        palette_serial = rd_palette_serial;
        have_palette = 1;
    }
    fog = rd_fog;
}

void mister_gl_hand(unsigned frame) {
    RD_FRAME* f = rd_frame;
    if (game_from != 0) {
        game_took[game_n++ % 128] = (uint32_t)(mister_us() - game_from);
    }
    pthread_mutex_lock(&lock);
    while (has_work || reading) {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);
    take(f, frame);
    pthread_mutex_lock(&lock);
    work.f = f, work.frame = frame;
    handed_n++;
    has_work = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    rd_frame = f == frames[0] ? frames[1] : frames[0];
    memcpy(rd_frame->background, f->background, sizeof rd_frame->background);   /* it lasts from frame to frame */
    rd_begin_frame();
}

/* The next game frame begun as late as it can be and still be made, recorded and waiting when "mvc2-show" comes to it, so
   its input is read as late as it can be. That moment is known: the pictures handed on before it take a refresh each from
   the last one shown. The game's and the recording's times are their longest of the last two seconds (the game's
   animation has a longer frame now and then, which must not come late), and a margin for the wake-ups */
#define SPAN 128
#define MARGIN_US 2500           /* MVC2_MARGIN=us: another */
void mister_gl_next(void) {
    static uint32_t drew[SPAN];
    static unsigned n;
    static int margin = -1;
    uint64_t now = mister_us(), last, due = 0, start;
    uint32_t game = 0, draw = 0;
    unsigned i, shown;
    struct timespec t;
    if (margin < 0) {
        margin = getenv("MVC2_MARGIN") != NULL ? atoi(getenv("MVC2_MARGIN")) : MARGIN_US;
        margin = margin < 0 ? 0 : margin > 8000 ? 8000 : margin;
        host_log("gl: a frame starts %d us earlier than it must", margin);
    }
    drew[n++ % SPAN] = last_draw_us;
    pthread_mutex_lock(&slock);
    last = shown_at, shown = shown_n;
    pthread_mutex_unlock(&slock);
    for (i = 0; i < SPAN && i < game_n; i++) {
        game = game_took[i] > game ? game_took[i] : game;
    }
    for (i = 0; i < SPAN && i < n; i++) {
        draw = drew[i] > draw ? drew[i] : draw;
    }
    /* a load's long frame isn't waited for again */
    game = game > refresh_us ? refresh_us : game;
    draw = draw > refresh_us ? refresh_us : draw;
    if (vsynced && apart && last != 0 && now - last < 4 * (uint64_t)refresh_us) {
        due = last + (uint64_t)(handed_n - shown) * refresh_us;
    }
    start = due - game - draw - (uint32_t)margin;
    if (due != 0 && start > now && start < now + 3 * (uint64_t)refresh_us) {
        t.tv_sec = (time_t)(start / 1000000u), t.tv_nsec = (long)(start % 1000000u) * 1000;
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL) == EINTR) {
        }
    }
    game_from = mister_us();
}

const RD_GL1_STATS* mister_gl_stats(void) {
    return piped ? &last_stats : &rd_gl1_stats;
}

uint32_t mister_gl_draw_us(void) {
    return last_draw_us;
}

void mister_gl_memory(RD_GL1_MEMORY* m) {
    if (piped) {
        pthread_mutex_lock(&lock);
        *m = last_memory;
        pthread_mutex_unlock(&lock);
    } else {
        rd_gl1_memory(m);
    }
}

void mister_gl_draw(void) {
    rd_gl1_end_frame();
}

void mister_gl_swap(void) {
    submit();
}

/* a whole picture shown, drawn by the time this returns */
void mister_gl_show(const uint32_t* argb) {
    if (!piped) {
        rd_gl1_show(argb);
        submit();
        return;
    }
    pthread_mutex_lock(&lock);
    while (has_work || reading) {
        pthread_cond_wait(&changed, &lock);
    }
    work.f = NULL, work.shown = argb;
    handed_n++;
    has_work = 1;
    pthread_cond_broadcast(&changed);
    while (has_work || reading) {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);
}

int mister_gl_crop(void) {
    return -1;
}

int mister_gl_vsynced(void) {
    return vsynced;
}

void mister_gl_watch(void) {
}

void mister_gl_exit(void) {
    if (piped) {
        pthread_mutex_lock(&lock);
        quit = 1;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
        pthread_join(thread, NULL);
        piped = 0;
        return;
    }
    close_all();
}
