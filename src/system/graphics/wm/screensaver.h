#ifndef SYSTEM_GRAPHICS_WM_SCREENSAVER_H
#define SYSTEM_GRAPHICS_WM_SCREENSAVER_H

#include "../../../kernel/types.h"

/* Load the saved timeout and style. Also starts the inactivity timer. */
void screensaver_init(void);

/* Feed any real key, mouse, or touch activity into the inactivity timer. */
void screensaver_touch_input(void);

/* Advance the inactivity timer and animation. Called once per WM poll. */
void screensaver_poll(uint64_t now_ns);

int screensaver_active(void);
int screensaver_can_dismiss(uint64_t now_ns);
void screensaver_activate(void);
void screensaver_dismiss(void);

/* Paint the whole screen; the caller owns the render lock and clip. */
void screensaver_draw(void);

int screensaver_timeout(void);
int screensaver_style(void);
/* Both return 1 when applied and persisted, 0 when the setting was applied
 * but the config file could not be written. */
int screensaver_set_timeout(int seconds);
int screensaver_set_style(int style);

#endif
