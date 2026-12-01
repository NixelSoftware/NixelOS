#ifndef SYSTEM_GRAPHICS_WM_TOUCHKBD_H
#define SYSTEM_GRAPHICS_WM_TOUCHKBD_H

#include "../../../kernel/types.h"

void touchkbd_show(void);
void touchkbd_hide(void);
int  touchkbd_visible(void);
int  touchkbd_contains(int32_t x, int32_t y);
int  touchkbd_top(void);
void touchkbd_draw(void);
int  touchkbd_tap(int32_t x, int32_t y);

#endif
