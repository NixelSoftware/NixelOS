#ifndef BOARD_SMDK6410_S3C_LCD_H
#define BOARD_SMDK6410_S3C_LCD_H

#include "types.h"

void     s3c_lcd_init(void);
uint32_t s3c_lcd_base(void);
uint32_t s3c_lcd_width(void);
uint32_t s3c_lcd_height(void);

void s3c_lcd_fill(uint32_t color);
void s3c_lcd_rect(int x, int y, int width, int height, uint32_t color);
void s3c_lcd_pixel(int x, int y, uint32_t color);
void s3c_lcd_text(int x, int y, const char* text, uint32_t fg, uint32_t bg,
                  uint32_t scale);
void s3c_lcd_hex(int x, int y, uint32_t value, uint32_t fg, uint32_t bg,
                 uint32_t scale);

#endif
