/* pandory_menu.h  The port's menu over the stopped game (pandory_menu.c): 1 and 2 together open and close it */
#ifndef PANDORY_MENU_H
#define PANDORY_MENU_H

#include <stdint.h>

enum { PM_UP = 1, PM_DOWN = 2, PM_LEFT = 4, PM_RIGHT = 8, PM_OK = 16, PM_CLOSE = 32 };
enum { PM_STAY, PM_RESUME, PM_SETTINGS, PM_QUIT };
void pandory_menu_open(int settings);   /* settings: the arcade's can be changed (not the Dreamcast version's) */
int pandory_menu_keys(int held);        /* once a frame, the keys held: what was chosen */
void pandory_menu_draw(uint32_t* argb); /* over a picture of RD_WIDTH by RD_HEIGHT */
void pandory_unpack_draw(uint32_t* argb, unsigned percent);     /* the first start's screen */

#endif
