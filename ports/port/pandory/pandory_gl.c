/*
 * pandory_gl.c  The picture on the Pandory DX: the frame's lists drawn by OpenGL 1.x's fixed function (rd_gl1, the
 * MiSTer's renderer, unchanged) through gl4es (desktop GL on GLES2, shipped as libs/libGL.so.1), on the Mali-400, in a
 * window SDL 2.0.7 opens. It takes the place of upstream's mister_pinedra.c: the same mister_gl_* calls.
 *
 * The lists are drawn on a thread of their own (always, MVC2_PIPE=0 for the game's thread), which opens the window and
 * the GL and keeps the context current all its life (a context handed on or released blanks the screen on this box:
 * playbook 6.2), while the game makes the next frame on its thread. The swap is followed by a wait for the panel's
 * next refresh through DRM_IOCTL_WAIT_VBLANK (the box's SDL presents without waiting), so the whole loop is paced by
 * the display, 59.5 Hz, and the sound follows what is shown (mister_audio.c's frame_rate).
 *
 * MVC2_GL=null: nothing is drawn or shown, for a test with no GPU (qemu); the game runs on the clock.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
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

static SDL_Window* window;
static SDL_GLContext context;
static void* lib;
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
    host_log("gl: the display refreshes at %.3f Hz, the game follows it", 1000.0 / ms);
    return 1;
}

/* ---- the window and the GL ---- */

static void* gl_proc(const char* name) {
    void* p = lib != NULL ? dlsym(lib, name) : NULL;
    return p != NULL ? p : (void*)SDL_GL_GetProcAddress(name);
}

static void close_gl(void) {
    if (opened) {
        rd_gl1_quit();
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

/* on the drawing thread */
static int open_gl(void) {
    const char* path = getenv("MVC2_LIBGL");
    const char* words = getenv("MVC2_GL1");
    char own[512];
    int w = RD_WIDTH, h = RD_HEIGHT;
    if (getenv("MVC2_GL") != NULL && strcmp(getenv("MVC2_GL"), "null") == 0) {
        null_gl = 1;
        host_log("gl: null (nothing drawn or shown)");
        return 1;
    }
    /* gl4es: GLES2 under it, no banner, mediump in the fragment shaders (the Mali-400 has no highp there) */
    setenv("LIBGL_ES", "2", 1);
    setenv("LIBGL_NOBANNER", "1", 0);
    setenv("LIBGL_NOHIGHP", "1", 0);
    if (path == NULL) {
        snprintf(own, sizeof own, "libs/libGL.so.1");
        path = access(own, R_OK) == 0 ? own : "libGL.so.1";
    }
    lib = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (lib == NULL) {
        host_log("gl: %s", dlerror());
        return 0;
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
    window = SDL_CreateWindow("Marvel vs. Capcom 2", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, RD_WIDTH, RD_HEIGHT,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP | SDL_WINDOW_SHOWN);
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
    if (w < RD_WIDTH || h < RD_HEIGHT) {
        w = RD_WIDTH, h = RD_HEIGHT;
    }
    /* RGBA8 textures, sprite tiles pooled, the opaque list nearest first so the GPU skips what it hides. No "mips":
       it asks for GL_GENERATE_MIPMAP, which gl4es on GLES2 does not do, so every such texture is incomplete and
       samples black (found with ports/pandory/tests/gl4es_modes on the PC: all 24 shading modes then match native GL) */
    rd_gl1_options(words != NULL ? words : "less pool");
    rd_gl1_size(RD_WIDTH, RD_HEIGHT);
    if (!rd_gl1_init(gl_proc)) {
        host_log("gl: rd_gl1 could not start (the GL's calls or texture units fall short)");
        close_gl();
        return 0;
    }
    opened = 1;
    vsynced = vblank_open();
    return 1;
}

static void pin(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof set, &set) != 0) {
        host_log("gl: no CPU %d for the thread", cpu);
    }
}

static void swap_now(void) {
    static uint64_t swap_sum, wait_sum, worst_swap;
    static unsigned n;
    uint64_t a, b, c;
    if (null_gl) {
        return;
    }
    a = mister_us();
    SDL_GL_SwapWindow(window);
    b = mister_us();
    if (vsynced && getenv("MVC2_SWAPWAIT") == NULL) {
        vblank(1, NULL);
    }
    c = mister_us();
    swap_sum += b - a, wait_sum += c - b, worst_swap = b - a > worst_swap ? b - a : worst_swap;
    if (++n == 300) {
        host_log("gl: a swap takes %.2f ms (worst %.2f), the refresh wait after it %.2f ms, over 300 frames",
                 swap_sum / 300000.0, worst_swap / 1000.0, wait_sum / 300000.0);
        swap_sum = wait_sum = worst_swap = 0, n = 0;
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
static uint64_t took_at, cycle_us;  /* when the drawing last took a frame, and the time since the one before */
static uint64_t game_from;          /* when the game frame began */
static uint32_t game_took[8], game_n;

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

static void* render_main(void* arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "mvc2-gl");
    if (getenv("MVC2_GL_CPU") != NULL) {
        pin(atoi(getenv("MVC2_GL_CPU")));
    }
    {
        int ok = open_gl();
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
            if (!null_gl) {
                rd_gl1_show(work.shown);
            }
            pthread_mutex_lock(&lock);
            reading = 0;
            pthread_cond_broadcast(&changed);
            pthread_mutex_unlock(&lock);
            swap_now();
            continue;
        }
        t0 = mister_us();
        cycle_us = took_at != 0 ? t0 - took_at : 0;
        took_at = t0;
        pthread_mutex_unlock(&lock);
        if (!null_gl) {
            rd_gl1_draw_frame(f, palette, &fog);
        }
        pthread_mutex_lock(&lock);
        last_stats = rd_gl1_stats;
        last_draw_us = (uint32_t)(mister_us() - t0);
        if (frame % 60 == 0 && !null_gl) {
            rd_gl1_memory(&last_memory);
        }
        reading = 0;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
        if (mister_gl_drawn != NULL) {
            mister_gl_drawn(frame);
        }
        swap_now();
    }
    close_gl();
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
    return open_gl();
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
        game_took[game_n++ % 8] = (uint32_t)(mister_us() - game_from);
    }
    pthread_mutex_lock(&lock);
    while (has_work || reading) {
        pthread_cond_wait(&changed, &lock);
    }
    pthread_mutex_unlock(&lock);
    take(f, frame);
    pthread_mutex_lock(&lock);
    work.f = f, work.frame = frame;
    has_work = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    rd_frame = f == frames[0] ? frames[1] : frames[0];
    memcpy(rd_frame->background, f->background, sizeof rd_frame->background);   /* it lasts from frame to frame */
    rd_begin_frame();
}

/* the next game frame begun as late as it can be and still be handed on when the drawing can take it, so its input
   is read as late as it can be: the drawing is paced by the refresh, and the game by the drawing */
void mister_gl_next(void) {
    uint64_t now = mister_us(), ready = 0, most = 0, start;
    struct timespec t;
    unsigned i;
    pthread_mutex_lock(&lock);
    if (has_work) {
        ready = took_at + cycle_us + last_draw_us;
    } else if (reading) {
        ready = took_at + last_draw_us;
    }
    pthread_mutex_unlock(&lock);
    for (i = 0; i < 8 && i < game_n; i++) {
        most = game_took[i] > most ? game_took[i] : most;
    }
    start = ready - most - 1500;
    if (ready != 0 && cycle_us != 0 && start > now && start < now + 50000) {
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
    } else if (!null_gl) {
        rd_gl1_memory(m);
    }
}

void mister_gl_draw(void) {
    if (!null_gl) {
        rd_gl1_end_frame();
    }
}

void mister_gl_swap(void) {
    swap_now();
}

/* a whole picture shown, drawn by the time this returns */
void mister_gl_show(const uint32_t* argb) {
    if (!piped) {
        if (!null_gl) {
            rd_gl1_show(argb);
        }
        swap_now();
        return;
    }
    pthread_mutex_lock(&lock);
    while (has_work || reading) {
        pthread_cond_wait(&changed, &lock);
    }
    work.f = NULL, work.shown = argb;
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
    return (opened || piped) && vsynced;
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
    close_gl();
}
