/* pandory_menu.c  The port's menu: go on, the volume, the arcade's settings, quit */
#include <stdio.h>

#include "menu_font.h"
#include "pandory_menu.h"
#include "rd.h"
#include "snd.h"

enum { ROW_RESUME, ROW_VOLUME, ROW_SETTINGS, ROW_QUIT, ROWS };
static int row, last, held_for, volume_was, with_settings;

void pandory_menu_open(int settings) {
    with_settings = settings;
    row = ROW_RESUME;
    last = ~0;                          /* what is held as it opens is no press */
    held_for = 0;
    volume_was = snd_volume();
}

static int leave(int what) {
    if (snd_volume() != volume_was) {
        snd_save_volume(snd_volume());  /* once, as it closes: the card is slow to write */
    }
    return what;
}

int pandory_menu_keys(int held) {
    int down = held & ~last, way = held & (PM_LEFT | PM_RIGHT);
    held_for = way != 0 && way == (last & (PM_LEFT | PM_RIGHT)) ? held_for + 1 : 0;
    last = held;
    if (down & PM_CLOSE) {
        return leave(PM_RESUME);
    }
    if (down & (PM_UP | PM_DOWN)) {
        do {
            row = (row + (down & PM_UP ? ROWS - 1 : 1)) % ROWS;
        } while (row == ROW_SETTINGS && !with_settings);
    }
    if (row == ROW_VOLUME && ((down & (PM_LEFT | PM_RIGHT)) || (held_for >= 24 && held_for % 6 == 0))) {
        int v = snd_volume() / 5 * 5 + (way & PM_LEFT ? -5 : 5);
        snd_set_volume(v < 0 ? 0 : v > 100 ? 100 : v);
    }
    if (down & PM_OK) {
        switch (row) {
        case ROW_RESUME: return leave(PM_RESUME);
        case ROW_SETTINGS: return leave(PM_SETTINGS);
        case ROW_QUIT: return leave(PM_QUIT);
        }
    }
    return PM_STAY;
}

static void centred(uint32_t* argb, int y, const char* s, uint32_t color, int scale) {
    menu_text(argb, RD_WIDTH, RD_HEIGHT, (RD_WIDTH - menu_width(s, scale)) / 2, y, s, color, scale);
}

void pandory_menu_draw(uint32_t* argb) {
    static const char* const help[ROWS] = { "A: BACK TO THE GAME", "LEFT AND RIGHT: CHANGE", "A: OPEN", "A: LEAVE THE GAME" };
    char volume[40];
    const char* names[ROWS] = { "RESUME", volume, "ARCADE SETTINGS", "QUIT" };
    int i, y = 168;
    snprintf(volume, sizeof volume, MENU_LEFT " VOLUME %d " MENU_RIGHT, snd_volume());
    for (i = 0; i < RD_WIDTH * RD_HEIGHT; i++) {
        argb[i] = 0xFF000000u | (argb[i] >> 2 & 0x3F3F3Fu);     /* the game at a quarter of its light */
    }
    centred(argb, 72, "MARVEL VS. CAPCOM 2", 0xFFFFFFFFu, 4);
    for (i = 0; i < ROWS; i++) {
        if (i == ROW_SETTINGS && !with_settings) {
            continue;
        }
        centred(argb, y, names[i], i == row ? 0xFFFFE060u : 0xFFB0B0B0u, i == row ? 4 : 3);
        y += 48;
    }
    centred(argb, 392, help[row], 0xFFFFFFFFu, 2);
    centred(argb, 420, "START, OR 1 AND 2 TOGETHER: CLOSE", 0xFFB0B0B0u, 2);
}

void pandory_unpack_draw(uint32_t* argb, unsigned percent) {
    char s[40];
    int x, y, full = 400 * (int)(percent > 100 ? 100 : percent) / 100;
    for (x = 0; x < RD_WIDTH * RD_HEIGHT; x++) {
        argb[x] = 0xFF000000u;
    }
    centred(argb, 96, "MARVEL VS. CAPCOM 2", 0xFFFFFFFFu, 4);
    centred(argb, 168, "FIRST START: UNPACKING THE GAME", 0xFFFFE060u, 3);
    for (y = 224; y < 256; y++) {
        for (x = 0; x < 400; x++) {
            int edge = y < 226 || y >= 254 || x < 2 || x >= 398;
            argb[y * RD_WIDTH + 120 + x] = edge ? 0xFFFFFFFFu : x < full ? 0xFFFFE060u : 0xFF303030u;
        }
    }
    snprintf(s, sizeof s, "%u PERCENT", percent);
    centred(argb, 272, s, 0xFFFFFFFFu, 3);
    centred(argb, 336, "THIS HAPPENS ONLY ONCE.", 0xFFB0B0B0u, 2);
    centred(argb, 360, "DO NOT SWITCH OFF.", 0xFFB0B0B0u, 2);
}
