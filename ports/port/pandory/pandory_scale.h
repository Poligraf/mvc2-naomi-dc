/*
 * pandory_scale.h  Where the 640 by 480 picture goes on a screen of any size (pure code: tests/scale_test.c).
 * The GPU draws the picture at its size on the screen; nothing is resized on the CPU.
 *   whole    the largest whole factor that fits, in the middle, black around it. The default.
 *   fit      as large as fits at 4:3. The default where a whole factor leaves less than 60% of the height, and where the
 *            screen is smaller than the picture.
 *   stretch  the whole screen, whatever its shape.
 * MVC2_SCALE=integer, fit or stretch chooses.
 */
#ifndef PANDORY_SCALE_H
#define PANDORY_SCALE_H

#include <string.h>

enum { PLACE_WHOLE, PLACE_FIT, PLACE_STRETCH };
typedef struct {
    int x, y, w, h;
    int how, times;                 /* PLACE_*; the whole factor */
    int small;                      /* the screen is smaller than the picture: detail is lost */
} PANDORY_PLACE;

static inline PANDORY_PLACE pandory_place(int sw, int sh, int pw, int ph, const char* want) {
    PANDORY_PLACE p = { 0, 0, sw, sh, PLACE_STRETCH, 0, sw < pw || sh < ph };
    int n = sw / pw < sh / ph ? sw / pw : sh / ph;
    int asked = want == NULL ? -1 : strcmp(want, "integer") == 0 ? PLACE_WHOLE : strcmp(want, "fit") == 0 ? PLACE_FIT :
                strcmp(want, "stretch") == 0 ? PLACE_STRETCH : -1;
    if (asked == PLACE_STRETCH) {
        return p;
    }
    if (n >= 1 && (asked == PLACE_WHOLE || (asked < 0 && ph * n * 10 >= sh * 6))) {
        p.how = PLACE_WHOLE, p.times = n;
        p.w = pw * n, p.h = ph * n;
    } else {
        p.how = PLACE_FIT;
        if ((long)sw * ph <= (long)sh * pw) {
            p.h = (int)((long)sw * ph / pw);
        } else {
            p.w = (int)((long)sh * pw / ph);
        }
    }
    p.x = (sw - p.w) / 2, p.y = (sh - p.h) / 2;
    return p;
}

#endif
