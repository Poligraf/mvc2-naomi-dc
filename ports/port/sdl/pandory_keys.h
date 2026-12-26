/*
 * pandory_keys.h  The Pandory DX cabinet's keys for this port, as pure code (no SDL), so a host test can check every
 * button. The cabinet's buttons are keyboard keys: arrows, A-F (P1) and K-P (P2) for the six buttons, 1 / 2 Start,
 * 5 / 6 Select. The layout copies the cabinet's Mortal Kombat remap (keymaps/mamemk.rmp): in columns, A/D the block
 * and run buttons, B/E the high and low punch, C/F the high and low kick. For this game:
 *
 *                 P1      P2
 *   assist 1      A       K        (MK: block)
 *   assist 2      D       N        (MK: run)
 *   heavy punch   B       L
 *   light punch   E       O
 *   heavy kick    C       M
 *   light kick    F       P
 *   start         1       2        (also the coin: the box is on free play)
 *   coin          5       6
 *   up/down/left/right    arrows / PageUp PageDown Home End
 *
 * Chords: 1 and 2 together open and close the port's menu (F1); hold Start (1, or 2) and press that player's assist 2
 * (D, or N) to quit, as in the cabinet's RetroArch (hold Start + button 4).
 */

#ifndef PANDORY_KEYS_H
#define PANDORY_KEYS_H

/* SDL's scancodes, written as numbers; input_sdl.c checks them against SDL's own */
enum {
    PK_A = 4, PK_B = 5, PK_C = 6, PK_D = 7, PK_E = 8, PK_F = 9, PK_K = 14, PK_L = 15, PK_M = 16, PK_N = 17, PK_O = 18,
    PK_P = 19, PK_1 = 30, PK_2 = 31, PK_5 = 34, PK_6 = 35, PK_RIGHT = 79, PK_LEFT = 80, PK_DOWN = 81, PK_UP = 82,
    PK_HOME = 74, PK_PAGEUP = 75, PK_END = 77, PK_PAGEDOWN = 78
};

/* the actions in the order of input_actions[]: up down left right b1 (light punch) b2 (heavy punch) b3 (assist 1)
   b4 (light kick) b5 (heavy kick) b6 (assist 2) start coin */
static const unsigned char pk_keys[2][12] = {
    { PK_UP, PK_DOWN, PK_LEFT, PK_RIGHT, PK_E, PK_B, PK_A, PK_F, PK_C, PK_D, PK_1, PK_5 },
    { PK_PAGEUP, PK_PAGEDOWN, PK_HOME, PK_END, PK_O, PK_L, PK_K, PK_P, PK_M, PK_N, PK_2, PK_6 }
};

enum { PK_NONE, PK_MENU, PK_QUIT };

typedef struct {
    unsigned char held[2];      /* Start 1, Start 2 */
    unsigned char latch;        /* the chord has fired: until both are up */
} PK_STATE;

/* a key event; the chord it completes, if any */
static inline int pk_event(PK_STATE* s, int scancode, int down) {
    if (scancode == PK_1 || scancode == PK_2) {
        s->held[scancode == PK_2] = (unsigned char)down;
        if (!s->held[0] && !s->held[1]) {
            s->latch = 0;
        }
        if (down && s->held[0] && s->held[1] && !s->latch) {
            s->latch = 1;
            return PK_MENU;
        }
        return PK_NONE;
    }
    if (down && ((scancode == PK_D && s->held[0]) || (scancode == PK_N && s->held[1]))) {
        return PK_QUIT;
    }
    return PK_NONE;
}

#endif
