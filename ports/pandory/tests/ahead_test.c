/* ahead_test.c  pandory_rom.c's thread: opened, asked and closed 300 times, from two threads, with a file of its own.
 *   gcc -fsanitize=thread -g -no-pie -Iport/include ahead_test.c ../../port/pandory/pandory_rom.c -lpthread && ./a.out */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../../port/pandory/pandory_rom.h"
static int logs;
void host_log(const char* f, ...) { (void)f; __atomic_add_fetch(&logs, 1, __ATOMIC_RELAXED); }
void pandory_off_cpu0(void) {}
uint32_t s3l_song_at(uint32_t i) { return i < 3 ? 0x40000 * (i + 1) : 0; }
static void* asker(void* a) { int i; for (i = 0; i < 100; i++) pandory_rom_ahead((uint32_t)(rand_r(a) % 0x300000), 0x40000); return NULL; }
int main(void) {
    char name[] = "/tmp/aheadXXXXXX";
    int fd = mkstemp(name), i;
    uint32_t size = 0x200000;       /* some asks lie past its end */
    void* m;
    unlink(name);
    if (ftruncate(fd, size) != 0) return 2;
    m = mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0);
    for (i = 0; i < 300; i++) {
        pthread_t t;
        unsigned a = (unsigned)i, b = a + 1000;
        pandory_rom_opened(fd, m, size);
        pthread_create(&t, NULL, asker, &a);
        asker(&b);
        if (i % 3 == 0) usleep(500);
        pthread_join(t, NULL);
        pandory_rom_closing();
    }
    pandory_rom_ahead(0, 1);        /* closed: nothing */
    printf("ok: 300 starts and stops, %d finished the songs\n", logs);
    return 0;
}
