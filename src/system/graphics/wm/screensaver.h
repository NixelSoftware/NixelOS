#ifndef SYSTEM_GRAPHICS_WM_SCREENSAVER_H
#define SYSTEM_GRAPHICS_WM_SCREENSAVER_H

#include "../../../kernel/types.h"


void screensaver_init(void);


void screensaver_touch_input(void);


void screensaver_poll(uint64_t now_ns);

int screensaver_active(void);
int screensaver_can_dismiss(uint64_t now_ns);
void screensaver_activate(void);
void screensaver_dismiss(void);


void screensaver_draw(void);

int screensaver_timeout(void);
int screensaver_style(void);


int screensaver_set_timeout(int seconds);
int screensaver_set_style(int style);

#endif
