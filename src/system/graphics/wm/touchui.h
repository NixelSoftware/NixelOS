#ifndef SYSTEM_GRAPHICS_WM_TOUCHUI_H
#define SYSTEM_GRAPHICS_WM_TOUCHUI_H

#include "../../../kernel/os_api.h"

uint8_t touchui_active(void);
void touchui_init(os_api_t* api);
void touchui_draw(void);
uint8_t touchui_tap(int32_t x, int32_t y);

#endif
