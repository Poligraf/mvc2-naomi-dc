/* pandory_rom.c  The songs' data read from the card ahead of the game, on a thread of its own. The game's thread takes the
 * next half buffer of a song from the mapped image every few frames: where that page is not in memory it waits for the USB
 * stick, which was seen to take 97 ms (the stick is mounted sync and has the log written to it too). The starts of the
 * songs, which a song also loops to, stay in memory, and so does the program's own code. MVC2_AHEAD=0: none of it */
#define _GNU_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>

#include "naomi_host.h"
#include "pandory_rom.h"

extern const char __executable_start[], etext[];
void pandory_off_cpu0(void);

#define ASKS 32u
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static struct { uint32_t at, size; } asks[ASKS];
static unsigned head, tail;
static int quit, running, rom_fd;
static uint32_t rom_size;
static const uint8_t* rom_map;
static pthread_t thread;

/* the file's pages, into the kernel's cache, which the mapping shares */
static void fetch(uint32_t at, uint32_t size) {
    static uint8_t buf[0x8000];
    while (size > 0 && at < rom_size) {
        uint32_t n = size < sizeof buf ? size : (uint32_t)sizeof buf;
        if (pread(rom_fd, buf, n, (off_t)at) <= 0) {
            return;
        }
        at += n, size -= n;
    }
}

static int keep(const void* p, size_t n) {
    uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE), from = (uintptr_t)p & ~(page - 1);
    return mlock((const void*)from, (uintptr_t)p + n - from) == 0;
}

static void* ahead(void* arg) {
    uint32_t at, n, i, kept = 0;
    int code;
    (void)arg;
    pthread_setname_np(pthread_self(), "mvc2-ahead");
    pandory_off_cpu0();
    code = keep(__executable_start, (size_t)(etext - __executable_start));
    for (i = 0; (at = s3l_song_at(i)) != 0; i++) {
        pthread_mutex_lock(&lock);
        n = quit;
        pthread_mutex_unlock(&lock);
        if (n) {
            return NULL;
        }
        fetch(at, PANDORY_SONG_KEPT);
        kept += (uint32_t)keep(rom_map + at, PANDORY_SONG_KEPT);
    }
    host_log("rom: %u of %u songs' starts kept in memory, the program's code %s", kept, i, code ? "too" : strerror(errno));
    for (;;) {
        pthread_mutex_lock(&lock);
        while (head == tail && !quit) {
            pthread_cond_wait(&changed, &lock);
        }
        if (quit) {
            pthread_mutex_unlock(&lock);
            return NULL;
        }
        at = asks[tail % ASKS].at, n = asks[tail % ASKS].size;
        tail++;
        pthread_mutex_unlock(&lock);
        fetch(at, n);
    }
}

/* never waits for the card; an ask too many is dropped (the game then reads for itself, as before) */
void pandory_rom_ahead(uint32_t at, uint32_t size) {
    if (!running) {
        return;
    }
    pthread_mutex_lock(&lock);
    if (head - tail < ASKS) {
        asks[head % ASKS].at = at, asks[head % ASKS].size = size;
        head++;
        pthread_cond_signal(&changed);
    }
    pthread_mutex_unlock(&lock);
}

void pandory_rom_opened(int fd, const uint8_t* map, uint32_t size) {
    const char* e = getenv("MVC2_AHEAD");
    pthread_attr_t a;
    struct sched_param sp = { 0 };
    if (running || map == NULL || (e != NULL && atoi(e) == 0)) {
        return;
    }
    rom_fd = fd, rom_map = map, rom_size = size, head = tail = 0, quit = 0;
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&a, SCHED_OTHER);
    pthread_attr_setschedparam(&a, &sp);
    running = pthread_create(&thread, &a, ahead, NULL) == 0;
    pthread_attr_destroy(&a);
}

void pandory_rom_closing(void) {
    if (!running) {
        return;
    }
    pthread_mutex_lock(&lock);
    quit = 1;
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&lock);
    pthread_join(thread, NULL);
    running = 0;
}
