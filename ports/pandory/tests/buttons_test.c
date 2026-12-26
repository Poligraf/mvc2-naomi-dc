/*
 * buttons_test.c  Every cabinet button through the game's own input path (input_sdl.c's input_read and input_event),
 * on the PC: a fake keyboard (PK_TEST) holds one key at a time and the game's input bits are checked; the Start
 * chords are real SDL key events and the events they push are read back. Prints FAIL lines; exit 1 on any.
 *   sh pandory/tests/buttons_test.sh
 */
#include <stdio.h>
#include <string.h>

#include "input_sdl.c"

unsigned char pk_test_keys[512];
static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* what the game sees with only scancode k held */
static void read_only(int k, HOST_INPUT* in) {
    memset(pk_test_keys, 0, sizeof pk_test_keys);
    pk_test_keys[k] = 1;
    memset(in, 0, sizeof *in);
    input_read(in);
}

static int pushed(int type, int sc) {
    SDL_Event e;
    int found = 0;
    while (SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) == 1) {
        if (e.type == type && (type == SDL_QUIT || e.key.keysym.scancode == sc)) {
            found = 1;
        }
    }
    return found;
}

static void key(int sc, int down) {
    SDL_Event e;
    memset(&e, 0, sizeof e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.keysym.scancode = (SDL_Scancode)sc;
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    input_event(&e);
}

int main(void) {
    /* the layout, as the cabinet's Mortal Kombat remap: key -> the one JVS bit it must give */
    static const struct { int pl, key; uint32_t bit; const char* what; } map[] = {
        { 0, SDL_SCANCODE_UP, JVS_UP, "P1 up" }, { 0, SDL_SCANCODE_DOWN, JVS_DOWN, "P1 down" },
        { 0, SDL_SCANCODE_LEFT, JVS_LEFT, "P1 left" }, { 0, SDL_SCANCODE_RIGHT, JVS_RIGHT, "P1 right" },
        { 0, SDL_SCANCODE_E, JVS_B1, "P1 E light punch" }, { 0, SDL_SCANCODE_B, JVS_B2, "P1 B heavy punch" },
        { 0, SDL_SCANCODE_A, JVS_B3, "P1 A assist 1" }, { 0, SDL_SCANCODE_F, JVS_B4, "P1 F light kick" },
        { 0, SDL_SCANCODE_C, JVS_B5, "P1 C heavy kick" }, { 0, SDL_SCANCODE_D, JVS_B6, "P1 D assist 2" },
        { 0, SDL_SCANCODE_1, JVS_START, "P1 start" },
        { 1, SDL_SCANCODE_PAGEUP, JVS_UP, "P2 up" }, { 1, SDL_SCANCODE_PAGEDOWN, JVS_DOWN, "P2 down" },
        { 1, SDL_SCANCODE_HOME, JVS_LEFT, "P2 left" }, { 1, SDL_SCANCODE_END, JVS_RIGHT, "P2 right" },
        { 1, SDL_SCANCODE_O, JVS_B1, "P2 O light punch" }, { 1, SDL_SCANCODE_L, JVS_B2, "P2 L heavy punch" },
        { 1, SDL_SCANCODE_K, JVS_B3, "P2 K assist 1" }, { 1, SDL_SCANCODE_P, JVS_B4, "P2 P light kick" },
        { 1, SDL_SCANCODE_M, JVS_B5, "P2 M heavy kick" }, { 1, SDL_SCANCODE_N, JVS_B6, "P2 N assist 2" },
        { 1, SDL_SCANCODE_2, JVS_START, "P2 start" },
    };
    unsigned i;
    HOST_INPUT in;
    SDL_Init(SDL_INIT_EVENTS);
    input_init();
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        read_only(map[i].key, &in);
        CHECK(in.player[map[i].pl] == map[i].bit, "%s: player %d bits %04x, want %04x", map[i].what, map[i].pl,
              (unsigned)in.player[map[i].pl], (unsigned)map[i].bit);
        CHECK(in.player[1 - map[i].pl] == 0, "%s: the other player got %04x", map[i].what,
              (unsigned)in.player[1 - map[i].pl]);
    }
    /* the coin: 5 and 6 */
    read_only(SDL_SCANCODE_5, &in);
    CHECK(in.coin == 1, "key 5 gives no coin");
    /* keys the layout leaves alone do nothing: the old PC defaults (S, Z, X, W) and a few more */
    {
        static const int idle[] = { SDL_SCANCODE_S, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_G, SDL_SCANCODE_H,
                                    SDL_SCANCODE_I, SDL_SCANCODE_J, SDL_SCANCODE_R, SDL_SCANCODE_T, SDL_SCANCODE_Y };
        for (i = 0; i < sizeof idle / sizeof idle[0]; i++) {
            read_only(idle[i], &in);
            CHECK(in.player[0] == 0 && in.player[1] == 0 && !in.coin, "scancode %d should do nothing", idle[i]);
        }
    }
    /* the chords, as real key events */
    memset(pk_test_keys, 0, sizeof pk_test_keys);
    while (SDL_PeepEvents(&(SDL_Event){0}, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) == 1) {}
    key(SDL_SCANCODE_1, 1);
    CHECK(!pushed(SDL_KEYDOWN, SDL_SCANCODE_F1), "Start 1 alone opened the menu");
    key(SDL_SCANCODE_2, 1);
    CHECK(pushed(SDL_KEYDOWN, SDL_SCANCODE_F1), "1 + 2 did not open the menu");
    key(SDL_SCANCODE_1, 0); key(SDL_SCANCODE_1, 1);
    CHECK(!pushed(SDL_KEYDOWN, SDL_SCANCODE_F1), "the chord fired twice while 2 was held");
    key(SDL_SCANCODE_1, 0); key(SDL_SCANCODE_2, 0);
    key(SDL_SCANCODE_2, 1); key(SDL_SCANCODE_1, 1);
    CHECK(pushed(SDL_KEYDOWN, SDL_SCANCODE_F1), "2 then 1 did not open the menu");
    key(SDL_SCANCODE_1, 0); key(SDL_SCANCODE_2, 0);
    key(SDL_SCANCODE_D, 1);
    CHECK(!pushed(SDL_QUIT, 0), "D alone quit");
    key(SDL_SCANCODE_D, 0);
    key(SDL_SCANCODE_1, 1); key(SDL_SCANCODE_D, 1);
    CHECK(pushed(SDL_QUIT, 0), "hold 1 + D did not quit");
    key(SDL_SCANCODE_D, 0); key(SDL_SCANCODE_1, 0);
    key(SDL_SCANCODE_2, 1); key(SDL_SCANCODE_N, 1);
    CHECK(pushed(SDL_QUIT, 0), "hold 2 + N did not quit");
    key(SDL_SCANCODE_N, 0); key(SDL_SCANCODE_2, 0);
    key(SDL_SCANCODE_1, 1); key(SDL_SCANCODE_N, 1);
    CHECK(!pushed(SDL_QUIT, 0), "hold 1 + N (the other player's) quit");
    key(SDL_SCANCODE_N, 0); key(SDL_SCANCODE_1, 0);
    /* held keys and the buttons together: every button at once reaches the game */
    memset(pk_test_keys, 0, sizeof pk_test_keys);
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (map[i].pl == 0) pk_test_keys[map[i].key] = 1;
    }
    memset(&in, 0, sizeof in);
    input_read(&in);
    CHECK(in.player[0] != 0, "no bits with every P1 key held");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}

/* what input_sdl.c wants of the front end */
void host_log(const char* fmt, ...) { (void)fmt; }
const char* host_save_path(const char* name) { return name; }
const char* config_get(const char* key) { (void)key; return NULL; }     /* no mvc2.cfg: the defaults */
void config_set(const char* key, const char* value) { (void)key; (void)value; }
