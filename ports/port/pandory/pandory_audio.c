/*
 * pandory_audio.c  The sound on the Pandory DX: upstream's MiSTer sound thread (mister_audio.c) with its output on
 * SDL's audio queue, the device's "internal" card (CLAUDE.md 8.1: AUDIODEV=internal from the launcher, the open
 * retried, then the other choice, every failure logged). Each frame's 44.1 kHz samples are resampled to 48 kHz and
 * stretched by up to 0.5% to keep about two and a half frames queued, by SDL's own count of the bytes it has left.
 *
 * Each frame's sound is made on a thread of its own (a second core) while the game makes the next frame
 * (MVC2_SNDTHREAD=0: on the game's thread): a sound call from the game first waits for it, and the calls the game
 * makes at a frame's start are kept and run after it, in their order.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include <SDL.h>

#include "mister_front.h"
#include "naomi_host.h"
#include "snd.h"

#define OUT_RATE 48000
#define TARGET 2.5                  /* frames kept queued */
#define FRAME_BYTES (OUT_RATE * 4 * snd_base_us() / 1e6)    /* a frame's, at the game's rate */
#define CEILING 24000               /* bytes queued at most, a write included (about 4 frames) */
#define MARGIN 800                  /* bytes a frame's length leaves under it, for the write's timing */
#define HOLD 4096                   /* samples held at most */

static int dev = -1;
static SDL_AudioDeviceID adev;
static int64_t pos;                 /* in 2^-32 of an input sample */
static int16_t in_last[2];
static double level = -1;
static double goal = TARGET;         /* frames kept queued: TARGET, fewer where the ceiling needs it */
static int dry, played, cut, most, held_frames, held_most;
static int16_t held[2 * HOLD];      /* samples made and not yet written: the ceiling's */
static int held_n;
static double after = -1;           /* bytes queued after the last write, read at after_us */
static uint64_t after_us;
static int64_t paid_us;             /* silence written for a queue run dry, paid from what frame_length owes */
static int comp = -1, comp_frames, comp_most;  /* the FPGA's speed-up code (-1 not read), the frames it was on */
static FILE* wav;                   /* MVC2_WAV: the frames' sound before the stretch */
static uint32_t wav_samples;
uint32_t mister_audio_queued, mister_audio_dry, mister_audio_dropped;
uint32_t mister_audio_make_us, mister_audio_wait_us;

static int threaded;
static pthread_t maker;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int go, busy, quit;
static struct {
    SND_WORK work;
    int a, b;
} pending[32];                      /* the game's calls while a frame is being made, run after it */
static int pending_n;

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24);
}

static void wav_header(void) {
    uint8_t h[44] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
                      0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 16, 0, 'd', 'a', 't', 'a' };
    put32(h + 4, 36 + wav_samples * 4);
    put32(h + 24, SND_RATE);
    put32(h + 28, SND_RATE * 4);
    put32(h + 40, wav_samples * 4);
    fseek(wav, 0, SEEK_SET);
    fwrite(h, 1, 44, wav);
    fseek(wav, 0, SEEK_END);
}

static unsigned read_at;    /* SDL has no read pointer: a new value each call, so the queue is never "stuck" */

/* the bytes SDL has still to play */
static int queued(void) {
    static unsigned n;
    read_at = ++n;
    comp = -1;
    return (int)SDL_GetQueuedAudioSize(adev);
}

static void put(const int16_t* s, int n) {
    if (n > 0 && SDL_QueueAudio(adev, s, (Uint32)n * 4) != 0) {
        static int told;
        if (told++ < 5) {
            host_log("audio: SDL_QueueAudio: %s", SDL_GetError());
        }
    }
}

/* n samples resampled and stretched after those held, up to room bytes of them put and the rest held; the bytes put */
static int queue(const int16_t* in, int n, double stretch, int room) {
    static int16_t out[2 * 2048];
    int64_t step = (int64_t)(4294967296.0 * SND_RATE / (OUT_RATE * (1.0 + stretch)));
    int o = 0;
    while (o < 2048) {
        int i = (int)(pos >> 32), c;
        int32_t f = (int32_t)((uint32_t)pos >> 17);
        if (i >= n) {
            break;
        }
        for (c = 0; c < 2; c++) {
            int32_t a = i == 0 ? in_last[c] : in[(i - 1) * 2 + c], b = in[i * 2 + c];
            out[o * 2 + c] = (int16_t)(a + (((b - a) * f + 16384) >> 15));
        }
        o++;
        pos += step;
    }
    pos -= (int64_t)n << 32;
    in_last[0] = in[(n - 1) * 2];
    in_last[1] = in[(n - 1) * 2 + 1];
    if (held_n + o > HOLD) {
        cut++;
        mister_audio_dropped++;
        o = HOLD - held_n;
    }
    memcpy(&held[held_n * 2], out, (size_t)o * 4);
    held_n += o;
    o = room / 4 < held_n ? room / 4 : held_n;
    o = o < 0 ? 0 : o;
    put(held, o);
    held_n -= o;
    memmove(held, &held[o * 2], (size_t)held_n * 4);
    if (held_n > 0) {
        held_frames++;
        held_most = held_n > held_most ? held_n : held_most;
    }
    return o * 4;
}

/* the speed-up code: at the start, and when it changes, a line a second at most */
static void watch_comp(int q) {
    (void)q;
    if (comp < 0) {
        return;
    }
    static int told = -2, missed;
    static uint64_t told_at;
    uint64_t now;
    if (comp > 0) {
        comp_frames++;
        comp_most = comp > comp_most ? comp : comp_most;
    }
    if (comp == told) {
        return;
    }
    now = mister_us();
    if (told != -2 && now - told_at < 1000000) {
        missed++;
        return;
    }
    if (told == -2 && comp < 0) {
        host_log("audio: the device doesn't report the FPGA's speed-up code");
    } else if (told == -2) {
        host_log("audio: the FPGA's speed-up code %d at the start (%d bytes queued)", comp, q);
    } else {
        host_log("audio: the FPGA's speed-up code %d at frame %d (%d bytes queued; %d changes not shown)", comp,
                 played, q, missed);
    }
    told = comp;
    told_at = now;
    missed = 0;
}

/* a frame's samples saved and played */
static void publish(const int16_t* s, int n) {
    static const int16_t quiet[2 * 2048];
    static unsigned last = ~0u;
    double frames, stretch;
    int q, stuck, room;
    uint64_t read_us = mister_us();
    if (n > 0 && wav != NULL) {
        fwrite(s, 4, (size_t)n, wav);
        wav_samples += (uint32_t)n;
    }
    if (dev < 0 || n <= 0 || (q = queued()) < 0) {
        return;
    }
    mister_audio_queued = (uint32_t)q;
    watch_comp(q);
    /* a queue the core doesn't read isn't dropped: a core just loaded starts at the next write it sees */
    stuck = read_at == last;
    last = read_at;
    frames = (q + held_n * 4) / FRAME_BYTES;
    /* two and a half frames, fewer where they and a frame and a half more would reach the ceiling (under 60 fps) */
    goal = (CEILING - 1.5 * FRAME_BYTES) / FRAME_BYTES;
    goal = goal < TARGET ? goal : TARGET;
    room = stuck ? 2048 * 4 : CEILING - q;
    if (frames < 0.25) {
        int fill = (int)((goal - 1) * OUT_RATE * snd_base_us() / 1e6);
        fill = fill < 2048 ? fill : 2048;
        put(quiet, fill);
        q += fill * 4;
        room -= fill * 4;
        level = goal - 1;
        paid_us += (int64_t)(fill * 1e6 / OUT_RATE);
        dry++;
        mister_audio_dry++;
    }
    level = level < 0 ? frames : level + (frames - level) * 0.05;
    stretch = (goal - level) * 0.0025;
    stretch = stretch > 0.005 ? 0.005 : stretch < -0.005 ? -0.005 : stretch;
    q += queue(s, n, stretch, room);
    played++;
    most = !stuck && q > most ? q : most;
    after = q, after_us = read_us;
}

/* the thread's own CPU time, so a core shared with another process doesn't count */
static uint64_t cpu_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

static void make(void) {
    const int16_t* s;
    uint64_t t0 = cpu_us();
    int n = snd_frame(&s);
    mister_audio_make_us = (uint32_t)(cpu_us() - t0);
    publish(s, n);
}

static void run_pending(void) {
    int i;
    pthread_mutex_lock(&lock);
    for (i = 0; i < pending_n; i++) {
        pthread_mutex_unlock(&lock);
        pending[i].work(pending[i].a, pending[i].b);
        pthread_mutex_lock(&lock);
    }
    pending_n = 0;
    pthread_mutex_unlock(&lock);
}

#ifndef SCHED_RESET_ON_FORK
#define SCHED_RESET_ON_FORK 0x40000000
#endif

static void* make_thread(void* arg) {
    /* MVC2_SNDCPU=N's CPU, MVC2_PIN's, else any: not the game thread's alone, which Pinedra's driver pins to one */
    const char* on = getenv("MVC2_SNDCPU");
    const char* nice = getenv("MVC2_SNDNICE");
    const char* fifo = getenv("MVC2_SNDFIFO");
    cpu_set_t set;
    long c, n = sysconf(_SC_NPROCESSORS_ONLN);
    (void)arg;
    pthread_setname_np(pthread_self(), "SDLAudio");    /* the name Pinedra's PND_AUDIO_CORE places */
    /* ahead of MiSTer's main program on CPU1, as Pinedra's driver thread is (nice -10): behind it, a frame's 3 ms of
       sound took a whole frame or more while the driver was busy, and the game waited for it */
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), nice != NULL ? atoi(nice) : -10);
    /* SCHED_FIFO 5 (MVC2_SNDFIFO=P, 0 for the nice alone): ahead of the driver's thread on CPU1 for the make, so the
       game's sound calls wait for the make alone */
    if (fifo == NULL || atoi(fifo) > 0) {
        struct sched_param sp;
        sp.sched_priority = fifo != NULL ? atoi(fifo) : 5;
        if (sched_setscheduler(0, SCHED_FIFO | SCHED_RESET_ON_FORK, &sp) == 0) {
            host_log("audio: its thread SCHED_FIFO %d", sp.sched_priority);
        } else {
            host_log("audio: its thread SCHED_FIFO %d: %s", sp.sched_priority, strerror(errno));
        }
    }
    CPU_ZERO(&set);
    if (on != NULL) {
        CPU_SET(atoi(on), &set);
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
    } else if (!mister_pin(1)) {
        for (c = 0; c < n && c < CPU_SETSIZE; c++) {
            CPU_SET(c, &set);
        }
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
    }
    for (;;) {
        pthread_mutex_lock(&lock);
        while (!go && !quit) {
            pthread_cond_wait(&changed, &lock);
        }
        go = 0;
        pthread_mutex_unlock(&lock);
        if (quit) {
            break;
        }
        make();
        run_pending();
        pthread_mutex_lock(&lock);
        busy = 0;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

/* the frame being made finished, and the calls kept meanwhile run (not from the maker's own calls) */
static void settle(void) {
    uint64_t t0;
    if (!threaded || pthread_equal(pthread_self(), maker)) {
        return;
    }
    pthread_mutex_lock(&lock);
    if (busy) {
        t0 = mister_us();
        while (busy) {
            pthread_cond_wait(&changed, &lock);
        }
        mister_audio_wait_us += (uint32_t)(mister_us() - t0);
    }
    pthread_mutex_unlock(&lock);
}

static int defer(SND_WORK work, int a, int b) {
    int taken = 0;
    pthread_mutex_lock(&lock);
    if (busy && pending_n < 32 && !pthread_equal(pthread_self(), maker)) {
        pending[pending_n].work = work;
        pending[pending_n].a = a;
        pending[pending_n].b = b;
        pending_n++;
        taken = 1;
    }
    pthread_mutex_unlock(&lock);
    return taken;
}

/* SDL's audio opened on the stock card: AUDIODEV=internal (the launcher's), retried, then the other choice */
static int open_card(void) {
    SDL_AudioSpec want, have;
    int attempt;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        host_log("audio: SDL_INIT_AUDIO: %s", SDL_GetError());
        return 0;
    }
    SDL_zero(want);
    want.freq = OUT_RATE, want.format = AUDIO_S16SYS, want.channels = 2, want.samples = 1024;
    for (attempt = 0; attempt < 6; attempt++) {
        if (attempt == 3 && getenv("AUDIODEV") != NULL) {
            host_log("audio: AUDIODEV=%s failed three times: trying without it", getenv("AUDIODEV"));
            unsetenv("AUDIODEV");       /* never an empty string: ALSA would open a device with an empty name */
        }
        adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (adev != 0) {
            host_log("audio: opened, %d Hz, %d channels, %d frames a buffer (%s), AUDIODEV=%s", have.freq, have.channels,
                     have.samples, SDL_GetCurrentAudioDriver() != NULL ? SDL_GetCurrentAudioDriver() : "?",
                     getenv("AUDIODEV") != NULL ? getenv("AUDIODEV") : "(unset)");
            SDL_PauseAudioDevice(adev, 0);
            return 1;
        }
        host_log("audio: SDL_OpenAudioDevice (try %d): %s", attempt + 1, SDL_GetError());
        SDL_Delay(200);
    }
    return 0;
}

void mister_audio_open(void) {
    const char* w = getenv("MVC2_WAV");
    const char* t = getenv("MVC2_SNDTHREAD");
    if (w != NULL && (wav = fopen(w, "wb")) != NULL) {
        wav_header();
    }
    /* MVC2_AUDIO=0: the sound made but not played */
    if (snd_enabled() && (getenv("MVC2_AUDIO") == NULL || atoi(getenv("MVC2_AUDIO")) != 0)) {
        dev = open_card() ? 1 : -1;
        if (dev < 0) {
            host_log("audio: no sound card could be opened");
        } else {
            static const int16_t quiet[2 * 512];
            put(quiet, 512);    /* a period of silence first */
        }
    }
    /* the sound made on a thread of its own, which the launcher's PND_AUDIO_CORE=1 keeps off the game's CPU0 (by its
       name; MVC2_SNDTHREAD=0: on the game's thread) */
    if (snd_enabled() && (t == NULL || atoi(t) != 0) &&
        pthread_create(&maker, NULL, make_thread, NULL) == 0) {
        threaded = 1;
    }
    host_log("audio: %s, made %s", dev >= 0 ? "to SDL" : "not played",
             threaded ? "on a thread of its own" : "on the game's thread");
}

static int by_size(const void* a, const void* b) {
    uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return x < y ? -1 : x > y;
}

/* the game's frames a second: paced by the vblank, the refresh the driver's vsync follows (HDMI's, unless MiSTer.ini's
   vsync_adjust makes it the analog output's, mvc2.cfg's rate), measured as the middle half of 64 frames' lengths;
   else the rate. A test run's is the board's, as the PC's (the frames' lengths are the board's timer) */
static double frame_rate(uint64_t gap) {
    static uint32_t gaps[64], shown_us;
    static int n;
    if (mister_test_run() && getenv("MVC2_FPS") == NULL) {
        return 0;
    }
    if (!mister_gl_vsynced() || wav != NULL) {
        return mister_rate();
    }
    if (gap > 0 && gap < 100000) {
        gaps[n++] = (uint32_t)gap;
    }
    if (n == 64) {
        uint32_t sum = 0, mid;
        int i;
        qsort(gaps, 64, sizeof *gaps, by_size);
        for (i = 16; i < 48; i++) {
            sum += gaps[i];
        }
        mid = sum / 32;
        shown_us = mid > 1000000 / 70 && mid < 1000000 / 50 ? mid : shown_us;
        n = 0;
    }
    return shown_us != 0 ? 1e6 / shown_us : mister_rate();
}

/* a frame's sound as long as the frame took, up to two, while the game runs under 60 fps: the music keeps its time
   and the queue doesn't run dry (as on the 3DS and the PSP) */
static void frame_length(void) {
    static uint64_t last;
    static int64_t owed;
    static uint32_t more;
    uint64_t now = mister_us();
    int64_t base, room;
    snd_set_rate(frame_rate(last != 0 ? now - last : 0));   /* each frame: a restart puts the sound's statics back */
    base = snd_base_us();
    room = base;
    if (wav != NULL) {
        return;     /* a saved run's sound is the same every run (as on the PSP) */
    }
    if (last != 0) {
        /* no more than the sound's thread makes in 70% of the frame's time: more would hold the game up */
        double cost = (double)mister_audio_make_us / (base + more);
        if (cost > 0) {
            room = (int64_t)(0.7 * (double)(now - last) / cost) - base;
        }
        owed += (int64_t)(now - last) - (base + more) - paid_us;
        owed = owed < -(int64_t)base ? -(int64_t)base : owed > 4 * base ? 4 * base : owed;
        if (level > goal + 1.5 && owed > 0) {
            owed = 0;
        }
    }
    last = now;
    paid_us = 0;
    /* nor more than fits under the ceiling: what the last write left queued less what has played since, and the
       samples held */
    if (dev >= 0 && after >= 0) {
        double left = after - (double)(now - after_us) * OUT_RATE * 4 / 1e6;
        double fits = CEILING - MARGIN - (left > 0 ? left : 0) - held_n * 4;
        int64_t under = (int64_t)(fits * 1e6 / (OUT_RATE * 4)) - base;
        room = under < room ? under : room;
    }
    room = room < 0 ? 0 : room < base ? room : base;
    more = owed <= 0 ? 0 : owed < room ? (uint32_t)owed : (uint32_t)room;
    snd_set_frame_us(base + more);
}

void mister_audio_frame(void) {
    settle();
    frame_length();
    snd_prepare();
    snd_set_sync(settle);
    snd_set_defer(defer);
    if (!threaded) {
        make();
        return;
    }
    pthread_mutex_lock(&lock);
    busy = go = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

void mister_audio_idle(void) {
    settle();
}

void mister_audio_close(void) {
    settle();
    snd_set_sync(NULL);
    snd_set_defer(NULL);
    if (threaded) {
        pthread_mutex_lock(&lock);
        quit = 1;
        pthread_cond_broadcast(&changed);
        pthread_mutex_unlock(&lock);
        pthread_join(maker, NULL);
        threaded = 0;
    }
    if (wav != NULL) {
        wav_header();
        fclose(wav);
        wav = NULL;
    }
    if (dev >= 0) {
        host_log("audio: %d frames played, %d ran dry, %d holding samples back for the ceiling (at most %d), %d cut; "
                 "%d bytes queued at most; speed-up code on in %d frames (at most %d)%s",
                 played, dry, held_frames, held_most, cut, most, comp_frames, comp_most,
                 comp < 0 ? ", not reported" : "");
        SDL_CloseAudioDevice(adev);
        adev = 0;
        dev = -1;
    }
}
