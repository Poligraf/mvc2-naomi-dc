/*
 * pandory_start.h  The cabinet's two Start keys (pure code: tests/menu_test.c). 1 and 2 together open and close the
 * port's menu and give the game nothing, so a Start reaches the game only once it can't be half of the two: 6 frames
 * after its press, for 5 frames at least, and for as long as it is held.
 */
#ifndef PANDORY_START_H
#define PANDORY_START_H

enum { START_HOLD = 6, START_LEAST = 5 };
typedef struct {
    unsigned char down[2];          /* the keys as they are */
    unsigned char wait[2];          /* frames until the press goes to the game */
    unsigned char on[2], least[2];  /* the game has it, and for how many frames yet at least */
    unsigned char dead[2];          /* taken by the two together: nothing until let go */
    unsigned char latch, menu;      /* the two together have been counted; and not yet been asked for */
} PANDORY_START;

static inline void pandory_start_key(PANDORY_START* s, int side, int down) {
    int i;
    if (!down) {
        s->down[side] = s->dead[side] = 0;
        s->latch = s->latch && s->down[!side];
        return;
    }
    if (s->down[side]) {
        return;
    }
    s->down[side] = 1;
    if (!s->down[!side]) {
        s->wait[side] = START_HOLD;
        return;
    }
    s->menu |= !s->latch;
    s->latch = 1;
    for (i = 0; i < 2; i++) {
        s->wait[i] = s->on[i] = s->least[i] = 0;
        s->dead[i] = 1;
    }
}

/* once a frame: bit 0 the first player's Start as the game gets it, bit 1 the second's */
static inline unsigned pandory_start_frame(PANDORY_START* s) {
    unsigned bits = 0;
    int i;
    for (i = 0; i < 2; i++) {
        if (s->wait[i] != 0 && --s->wait[i] == 0) {
            s->on[i] = 1, s->least[i] = START_LEAST;
        }
        if (s->on[i]) {
            if (s->least[i] == 0 && !s->down[i]) {
                s->on[i] = 0;
                continue;
            }
            s->least[i] -= s->least[i] != 0;
            bits |= 1u << i;
        }
    }
    return bits;
}

/* the two pressed together since the last ask */
static inline int pandory_start_menu(PANDORY_START* s) {
    int m = s->menu;
    s->menu = 0;
    return m;
}

#endif
