#ifndef BOARD_IPHONE3G_S5L_LCD_H
#define BOARD_IPHONE3G_S5L_LCD_H

#include "types.h"

void     s5l_lcd_init(void);
uint32_t s5l_lcd_base(void);
uint32_t s5l_lcd_width(void);
uint32_t s5l_lcd_height(void);

void s5l_lcd_fill(uint16_t color);
void s5l_lcd_rect(int x, int y, int width, int height, uint16_t color);
void s5l_lcd_pixel(int x, int y, uint16_t color);
void s5l_lcd_text(int x, int y, const char* text, uint16_t fg, uint16_t bg,
                  uint32_t scale);
void s5l_lcd_hex(int x, int y, uint32_t value, uint16_t fg, uint16_t bg,
                 uint32_t scale);

#endif
