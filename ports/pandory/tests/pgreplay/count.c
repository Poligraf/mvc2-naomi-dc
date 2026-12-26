/* count.c  qemu-arm's "-d exec,nochain -one-insn-per-tb" log from stdin: the instructions between the first two calls
 * of mark(), by address (argv[1], hex) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned hit[1 << 21];
int main(int argc, char** argv) {
    unsigned mark = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 16) & ~1u : 0, i; int on = 0; char l[256]; unsigned long long n = 0;
    while (fgets(l, sizeof l, stdin)) {
        char* p = strchr(l, '/'); unsigned pc;
        if (strncmp(l, "Trace", 5) || !p) continue;
        pc = (unsigned)strtoul(p + 1, NULL, 16) & ~1u;
        if (pc == mark) { if (on++) break; }
        if (on) { n++; if (pc >> 1 < 1 << 21) hit[pc >> 1]++; }
    }
    printf("# %llu\n", n);
    for (i = 0; i < 1 << 21; i++) if (hit[i]) printf("%x %u\n", i << 1, hit[i]);
    return 0;
}
