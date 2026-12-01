#ifndef NIXEL_BOARD_GOYAVE_DISPLAY_H
#define NIXEL_BOARD_GOYAVE_DISPLAY_H

#include "types.h"

typedef struct {
    volatile uint32_t base;
    volatile uint32_t width;
    volatile uint32_t height;
    volatile uint32_t pitch;
    volatile uint32_t bpp;
    volatile uint32_t ctrl;
    volatile uint32_t layer;
    volatile uint16_t *fb16;
    volatile uint32_t *fb32;
} goyave_display_t;

extern goyave_display_t goyave_display;

uint32_t goyave_dispc_read(uint32_t offset);
void goyave_display_init(void);
uint16_t goyave_rgb(uint8_t r, uint8_t g, uint8_t b);
void goyave_display_rect(int x, int y, int width, int height, uint16_t color);
void goyave_display_clear(uint16_t color);
void goyave_display_text(int x, int y, const char *text, uint16_t color,
                         uint16_t bg, int scale);
void goyave_display_hex(int x, int y, uint32_t value, uint16_t color,
                        uint16_t bg, int scale);

#endif
