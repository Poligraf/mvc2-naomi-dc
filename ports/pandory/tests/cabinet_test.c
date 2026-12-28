/* cabinet_test.c  The input the cabinet runs (mister_input.c) on real key events through a pipe, the two Start keys, the
 * menu, and the picture's place on a screen; on the PC. FAIL lines and exit 1 on any. sh cabinet_test.sh [mutants] */
#define _GNU_SOURCE
#include "mister_input.c"
#include "pandory_scale.h"
#include "pandory_menu.h"
#include <stdarg.h>

static int fails, checks, vol = 100, saves;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)
void host_log(const char* f, ...) { (void)f; }
uint64_t mister_us(void) { static uint64_t t; return t += 16800; }
int snd_volume(void) { return vol; }
void snd_set_volume(int v) { vol = v; }
void snd_save_volume(int v) { vol = v; saves++; }
void pandory_unpack_show(uint32_t d, uint32_t t) { (void)d; (void)t; }
static int wr;
static void send(int code, int value) {
    struct input_event e;
    memset(&e, 0, sizeof e);
    e.type = EV_KEY, e.code = code, e.value = value;
    if (write(wr, &e, sizeof e) != sizeof e) CHECK(0, "pipe");
}
static HOST_INPUT rd1(void) { HOST_INPUT in; memset(&in, 0, sizeof in); mister_input_read(&in); return in; }
static void rest(void) { int i; for (i = 0; i < 20; i++) rd1(); mister_input_menu(); quit_req = 0; }

static void keys(void) {
    static const struct { int code, pl; uint32_t bit; const char* what; } m[] = {
        { KEY_UP, 0, JVS_UP, "P1 up" }, { KEY_DOWN, 0, JVS_DOWN, "P1 down" }, { KEY_LEFT, 0, JVS_LEFT, "P1 left" }, { KEY_RIGHT, 0, JVS_RIGHT, "P1 right" },
        { KEY_E, 0, JVS_B1, "E light punch" }, { KEY_B, 0, JVS_B2, "B heavy punch" }, { KEY_A, 0, JVS_B3, "A assist 1" },
        { KEY_F, 0, JVS_B4, "F light kick" }, { KEY_C, 0, JVS_B5, "C heavy kick" }, { KEY_D, 0, JVS_B6, "D assist 2" },
        { KEY_PAGEUP, 1, JVS_UP, "P2 up" }, { KEY_PAGEDOWN, 1, JVS_DOWN, "P2 down" }, { KEY_HOME, 1, JVS_LEFT, "P2 left" }, { KEY_END, 1, JVS_RIGHT, "P2 right" },
        { KEY_O, 1, JVS_B1, "O light punch" }, { KEY_L, 1, JVS_B2, "L heavy punch" }, { KEY_K, 1, JVS_B3, "K assist 1" },
        { KEY_P, 1, JVS_B4, "P light kick" }, { KEY_M, 1, JVS_B5, "M heavy kick" }, { KEY_N, 1, JVS_B6, "N assist 2" } };
    static const int none[] = { KEY_I, KEY_9, KEY_G, KEY_Z, KEY_SPACE };
    HOST_INPUT in; int i, p;
    for (i = 0; i < (int)(sizeof m / sizeof m[0]); i++) {
        send(m[i].code, 1); in = rd1();
        CHECK(in.player[m[i].pl] == m[i].bit && in.player[!m[i].pl] == 0, "%s: %x %x", m[i].what, in.player[0], in.player[1]);
        send(m[i].code, 2); in = rd1(); CHECK(in.player[m[i].pl] == m[i].bit, "%s held", m[i].what);
        send(m[i].code, 0); in = rd1(); CHECK(!in.player[0] && !in.player[1], "%s let go", m[i].what);
        CHECK(!quit_req && !mister_input_menu(), "%s: quit or menu", m[i].what);
    }
    for (i = 0; i < 5; i++) { send(none[i], 1); in = rd1(); CHECK(!in.player[0] && !in.player[1] && !in.coin && !quit_req, "key %d does something", none[i]); send(none[i], 0); rd1(); }
    for (p = 0; p < 2; p++) { send(p ? KEY_6 : KEY_5, 1); in = rd1(); CHECK(in.coin, "coin %d", p + 1); in = rd1(); CHECK(!in.coin, "coin %d twice", p + 1); send(p ? KEY_6 : KEY_5, 0); rd1(); }
}

/* which devices the game listens to, by their keys: the cabinet's buttons have no Enter (the game was deaf to them) */
static void kinds(void) {
    static const int cab[] = { KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_1, KEY_5, KEY_2, KEY_6,
        KEY_PAGEUP, KEY_PAGEDOWN, KEY_HOME, KEY_END, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P };
    unsigned long k[KEY_MAX / (8 * sizeof(long)) + 1]; int i;
#define SET(c) (k[(c) / (8 * sizeof(long))] |= 1ul << ((c) % (8 * sizeof(long))))
    memset(k, 0, sizeof k);
    CHECK(kind(k, "gpio-keys") == KIND_KEYBOARD, "the cabinet's buttons by name");
    CHECK(kind(k, "Power Button") == KIND_NONE, "a device with no keys");
    for (i = 0; i < (int)(sizeof cab / sizeof cab[0]); i++) SET(cab[i]);
    CHECK(kind(k, "gpio-keys") == KIND_KEYBOARD, "the cabinet's buttons");
    CHECK(kind(k, "another box's buttons") == KIND_KEYBOARD, "the cabinet's buttons by their keys");
    for (i = 1; i < 120; i++) SET(i);
    CHECK(kind(k, "K103C") == KIND_KEYBOARD, "a USB keyboard");
    memset(k, 0, sizeof k); SET(KEY_POWER); CHECK(kind(k, "Power Button") == KIND_NONE, "the power button");
    memset(k, 0, sizeof k); SET(BTN_LEFT); SET(BTN_RIGHT); CHECK(kind(k, "Mouse") == KIND_NONE, "a mouse");
    memset(k, 0, sizeof k); SET(BTN_SOUTH); SET(BTN_START); CHECK(kind(k, "Pad") == KIND_PAD, "a pad");
    memset(k, 0, sizeof k); SET(BTN_JOYSTICK); CHECK(kind(k, "Stick") == KIND_PAD, "a stick");
}

static void starts(void) {
    int p, len, gap, i;
    for (p = 0; p < 2; p++) for (len = 0; len <= 30; len++) {       /* 0: down and up between two frames */
        int on = 0, edges = 0, was = 0, first = -1, other = 0, k = p ? KEY_2 : KEY_1;
        send(k, 1); if (!len) send(k, 0);
        for (i = 0; i < 60; i++) {
            HOST_INPUT in; int b;
            if (len && i == len) send(k, 0);
            in = rd1(); b = in.player[p] == JVS_START; other |= in.player[!p] != 0;
            if (b && first < 0) first = i;
            edges += b && !was, on += b, was = b;
        }
        CHECK(edges == 1 && first == START_HOLD - 1 && on >= START_LEAST && !was && !other, "start %d for %d frames: %d presses, first %d, %d on", p + 1, len, edges, first, on);
        if (len > START_HOLD + START_LEAST) CHECK(on == len - START_HOLD + 1, "start %d held %d: on %d", p + 1, len, on);
        CHECK(!mister_input_menu() && !quit_req, "start alone opens the menu or quits");
    }
    for (p = 0; p < 2; p++) for (gap = 0; gap < START_HOLD; gap++) for (len = 1; len < 30; len += 7) {
        int any = 0, menus = 0, a = p ? KEY_2 : KEY_1, b = p ? KEY_1 : KEY_2; HOST_INPUT in;
        for (i = 0; i < 80; i++) {
            if (i == 0) send(a, 1);
            if (i == gap) send(b, 1);
            if (i == gap + len) send(a, 0);
            if (i == gap + len + 4) { send(a, 1); }                 /* one again while the other is still held */
            if (i == gap + len + 8) { send(a, 0); send(b, 0); }
            in = rd1(); any |= in.player[0] | in.player[1]; menus += mister_input_menu();
        }
        CHECK(!any, "1+2, %d frames apart, reached the game", gap);
        CHECK(menus == 1, "1+2 %d apart, held %d: the menu asked for %d times", gap, len, menus);
        send(a, 1); any = 0; for (i = 0; i < 12; i++) any |= rd1().player[p]; send(a, 0); rest();
        CHECK(any == JVS_START, "start dead after 1+2");
    }
    for (p = 0; p < 2; p++) {
        send(p ? KEY_2 : KEY_1, 1); rd1(); CHECK(!mister_input_quit(), "quit on start");
        send(p ? KEY_D : KEY_N, 1); rd1(); CHECK(!mister_input_quit(), "quit on the other player's assist 2"); send(p ? KEY_D : KEY_N, 0);
        send(p ? KEY_N : KEY_D, 1); rd1(); CHECK(mister_input_quit(), "start + assist 2 of player %d does not quit", p + 1);
        send(p ? KEY_N : KEY_D, 0); send(p ? KEY_2 : KEY_1, 0); rest();
    }
}

static void menu(void) {
    int i;
#define TAP(k) (pandory_menu_keys(k) | pandory_menu_keys(0) << 4)
    vol = 100; pandory_menu_open(1);
    for (i = 0; i < 40; i++) CHECK(pandory_menu_keys(PM_OK | PM_CLOSE) == PM_STAY, "a key held as the menu opens is a press");
    pandory_menu_keys(0);
    CHECK(TAP(PM_OK) == PM_RESUME, "A on RESUME");
    pandory_menu_open(1); pandory_menu_keys(0); CHECK(TAP(PM_CLOSE) == PM_RESUME && saves == 0, "Start closes, nothing saved");
    pandory_menu_open(1); pandory_menu_keys(0); TAP(PM_DOWN); CHECK(TAP(PM_LEFT) == PM_STAY && vol == 95 && saves == 0, "volume down: %d", vol);
    TAP(PM_RIGHT); TAP(PM_RIGHT); CHECK(vol == 100, "volume's top: %d", vol);
    for (i = 0; i < 400; i++) pandory_menu_keys(PM_LEFT);
    CHECK(vol == 0, "held left: %d", vol); pandory_menu_keys(0);
    CHECK(TAP(PM_OK) == PM_STAY, "A on VOLUME"); TAP(PM_CLOSE); CHECK(saves == 1, "saved once: %d", saves);
    pandory_menu_open(1); pandory_menu_keys(0); TAP(PM_DOWN); TAP(PM_DOWN); CHECK(TAP(PM_OK) == PM_SETTINGS, "the settings");
    pandory_menu_open(1); pandory_menu_keys(0); TAP(PM_UP); CHECK(TAP(PM_OK) == PM_QUIT, "quit");
    pandory_menu_open(0); pandory_menu_keys(0); TAP(PM_DOWN); TAP(PM_DOWN); CHECK(TAP(PM_OK) == PM_QUIT, "the Dreamcast's menu has no settings");
    pandory_menu_open(0); pandory_menu_keys(0); TAP(PM_UP); TAP(PM_UP); TAP(PM_LEFT); CHECK(vol == 0 && TAP(PM_OK) == PM_STAY, "up over the settings");
}

static void place(void) {
    static const struct { int sw, sh; const char* want; int how, x, y, w, h, small; } t[] = {
        { 640, 480, NULL, PLACE_WHOLE, 0, 0, 640, 480, 0 }, { 1280, 720, NULL, PLACE_WHOLE, 320, 120, 640, 480, 0 },
        { 1280, 720, "fit", PLACE_FIT, 160, 0, 960, 720, 0 }, { 1280, 720, "stretch", PLACE_STRETCH, 0, 0, 1280, 720, 0 },
        { 1280, 720, "rubbish", PLACE_WHOLE, 320, 120, 640, 480, 0 }, { 1024, 600, NULL, PLACE_WHOLE, 192, 60, 640, 480, 0 },
        { 1920, 1080, NULL, PLACE_WHOLE, 320, 60, 1280, 960, 0 }, { 1280, 960, NULL, PLACE_WHOLE, 0, 0, 1280, 960, 0 },
        { 1440, 900, NULL, PLACE_FIT, 120, 0, 1200, 900, 0 }, { 384, 224, NULL, PLACE_FIT, 43, 0, 298, 224, 1 },
        { 336, 240, NULL, PLACE_FIT, 8, 0, 320, 240, 1 }, { 480, 640, "integer", PLACE_FIT, 0, 140, 480, 360, 1 } };
    int i;
    for (i = 0; i < (int)(sizeof t / sizeof t[0]); i++) {
        PANDORY_PLACE p = pandory_place(t[i].sw, t[i].sh, 640, 480, t[i].want);
        CHECK(p.how == t[i].how && p.x == t[i].x && p.y == t[i].y && p.w == t[i].w && p.h == t[i].h && p.small == t[i].small,
              "%dx%d %s: how %d at %d,%d %dx%d small %d", t[i].sw, t[i].sh, t[i].want ? t[i].want : "", p.how, p.x, p.y, p.w, p.h, p.small);
    }
}

int main(void) {
    int fd[2];
    if (pipe2(fd, O_NONBLOCK)) return 2;
    wr = fd[1]; devs[0].fd = fd[0]; ndevs = 1; next_scan = ~0ull; joy_tried = 1;
    kinds(); keys(); starts(); menu(); place();
    printf("%s: %d checks, %d failed\n", fails ? "FAILED" : "ALL PASS", checks, fails);
    return fails != 0;
}
