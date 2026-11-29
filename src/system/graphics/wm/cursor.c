#include "cursor.h"
#include "../../../kernel/drivers/display.h"
#ifdef NIXEL_ARM
#include "touchui.h"
#endif

#define CURSOR_WIDTH 12
#define CURSOR_HEIGHT 19

static int32_t cursor_x = 400;
static int32_t cursor_y = 300;
static int32_t last_rendered_x = 400;
static int32_t last_rendered_y = 300;

static const uint8_t cursor_sprite[CURSOR_HEIGHT][CURSOR_WIDTH] = {
    {1,0,0,0,0,0,0,0,0,0,0,0},
    {1,1,0,0,0,0,0,0,0,0,0,0},
    {1,2,1,0,0,0,0,0,0,0,0,0},
    {1,2,2,1,0,0,0,0,0,0,0,0},
    {1,2,2,2,1,0,0,0,0,0,0,0},
    {1,2,2,2,2,1,0,0,0,0,0,0},
    {1,2,2,2,2,2,1,0,0,0,0,0},
    {1,2,2,2,2,2,2,1,0,0,0,0},
    {1,2,2,2,2,2,2,2,1,0,0,0},
    {1,2,2,2,2,2,2,2,2,1,0,0},
    {1,2,2,2,2,2,1,1,1,1,1,0},
    {1,2,2,1,2,2,1,0,0,0,0,0},
    {1,2,1,0,1,2,2,1,0,0,0,0},
    {1,1,0,0,1,2,2,1,0,0,0,0},
    {1,0,0,0,0,1,2,2,1,0,0,0},
    {0,0,0,0,0,1,2,2,1,0,0,0},
    {0,0,0,0,0,0,1,2,2,1,0,0},
    {0,0,0,0,0,0,1,2,2,1,0,0},
    {0,0,0,0,0,0,0,1,1,0,0,0}
};

extern void display_blit_cursor_region(int32_t bx, int32_t by, int32_t bw, int32_t bh,
                                       int32_t cur_x, int32_t cur_y,
                                       const uint8_t sprite[19][12]);

void draw_cursor(int32_t x, int32_t y) {
    uint32_t* buf = display_get_backbuffer();
    if (!buf) return;

    for (int r = 0; r < CURSOR_HEIGHT; r++) {
        int py = y + r;
        if (py < 0 || py >= SCREEN_HEIGHT) continue;
        for (int c = 0; c < CURSOR_WIDTH; c++) {
            int px = x + c;
            if (px < 0 || px >= SCREEN_WIDTH) continue;

            uint8_t pixel = cursor_sprite[r][c];
            if (pixel == 1) {
                buf[py * SCREEN_WIDTH + px] = COLOR_BLACK;
            } else if (pixel == 2) {
                buf[py * SCREEN_WIDTH + px] = COLOR_WHITE;
            }
        }
    }
}

void wm_cursor_move(int32_t x, int32_t y, uint8_t fast_update) {
#ifdef NIXEL_ARM
    if (touchui_active()) return;
#endif
    if (x == last_rendered_x && y == last_rendered_y) return;

    cursor_x = x;
    cursor_y = y;

    if (fast_update) {
        /* Restore only the old footprint, then paint the new one. A long
         * pointer move must not copy the entire rectangle between positions. */
        display_blit_rect(last_rendered_x, last_rendered_y, CURSOR_WIDTH, CURSOR_HEIGHT);
        display_blit_cursor_region(cursor_x, cursor_y, CURSOR_WIDTH, CURSOR_HEIGHT,
                                   cursor_x, cursor_y, cursor_sprite);

        last_rendered_x = cursor_x;
        last_rendered_y = cursor_y;
    }
}

void wm_cursor_draw(void) {
#ifdef NIXEL_ARM
    if (touchui_active()) return;
#endif
    display_blit_cursor_region(cursor_x, cursor_y, CURSOR_WIDTH, CURSOR_HEIGHT,
                               cursor_x, cursor_y, cursor_sprite);
    last_rendered_x = cursor_x;
    last_rendered_y = cursor_y;
}
void wm_cursor_erase(void) {
#ifdef NIXEL_ARM
    if (touchui_active()) return;
#endif
    display_blit_rect(last_rendered_x, last_rendered_y, CURSOR_WIDTH, CURSOR_HEIGHT);
}
