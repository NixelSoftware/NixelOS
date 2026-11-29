#include "types.h"
#include "s5l_lcd.h"
#include "font_8x8.h"

#define LCD_BASE 0x38900000u

#define LCD_WINDOW1 0x58u
#define LCD_WINDOW2 0x70u
#define WINDOW_HSPAN  0x00u
#define WINDOW_SFN    0x04u
#define WINDOW_ADDR   0x08u
#define WINDOW_SIZE   0x0Cu

#define LCD_DEFAULT_FB 0x0FD00000u
#define LCD_DEFAULT_WIDTH  320u
#define LCD_DEFAULT_HEIGHT 480u

static uint16_t* framebuffer;
static uint32_t fb_base;
static uint32_t fb_width;
static uint32_t fb_height;
static uint32_t fb_stride;

static inline uint32_t lcd_reg(uint32_t window, uint32_t offset) {
    return *(volatile uint32_t*)(LCD_BASE + window + offset);
}

static int in_ram(uint32_t address) {
    return address >= 0x08000000u && address < 0x10000000u;
}

static void select_window(uint32_t window) {
    uint32_t address = lcd_reg(window, WINDOW_ADDR);
    uint32_t size = lcd_reg(window, WINDOW_SIZE);
    uint32_t hspan = lcd_reg(window, WINDOW_HSPAN);

    if (!in_ram(address))
        return;

    fb_base = address;
    fb_width = (size >> 16) & 0x3FFu;
    fb_height = size & 0x3FFu;
    fb_stride = hspan / 2u;

    if (fb_width == 0 || fb_width > 2048u)
        fb_width = LCD_DEFAULT_WIDTH;
    if (fb_height == 0 || fb_height > 2048u)
        fb_height = LCD_DEFAULT_HEIGHT;
    if (fb_stride < fb_width)
        fb_stride = fb_width;
}

void s5l_lcd_init(void) {
    select_window(LCD_WINDOW2);

    if (fb_base == 0) {
        select_window(LCD_WINDOW1);
    }

    if (fb_base == 0) {
        fb_base = LCD_DEFAULT_FB;
        fb_width = LCD_DEFAULT_WIDTH;
        fb_height = LCD_DEFAULT_HEIGHT;
        fb_stride = LCD_DEFAULT_WIDTH;
    }

    framebuffer = (uint16_t*)fb_base;
}

uint32_t s5l_lcd_base(void) {
    return fb_base;
}

uint32_t s5l_lcd_width(void) {
    return fb_width;
}

uint32_t s5l_lcd_height(void) {
    return fb_height;
}

void s5l_lcd_pixel(int x, int y, uint16_t color) {
    if (x < 0 || y < 0 || (uint32_t)x >= fb_width || (uint32_t)y >= fb_height)
        return;
    framebuffer[(uint32_t)y * fb_stride + (uint32_t)x] = color;
}

void s5l_lcd_rect(int x, int y, int width, int height, uint16_t color) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + width;
    int y1 = y + height;

    if (x1 > (int)fb_width)
        x1 = (int)fb_width;
    if (y1 > (int)fb_height)
        y1 = (int)fb_height;
    if (x0 >= x1 || y0 >= y1)
        return;

    for (int row = y0; row < y1; row++) {
        uint16_t* line = framebuffer + (uint32_t)row * fb_stride;
        for (int col = x0; col < x1; col++)
            line[col] = color;
    }
}

void s5l_lcd_fill(uint16_t color) {
    s5l_lcd_rect(0, 0, (int)fb_width, (int)fb_height, color);
}

static void draw_char(int x, int y, uint8_t ch, uint16_t fg, uint32_t scale) {
    const uint8_t* glyph = font_8x8[ch & 0x7Fu];

    for (uint32_t row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < 8; col++) {
            if (!(bits & (0x80u >> col)))
                continue;
            for (uint32_t sy = 0; sy < scale; sy++) {
                for (uint32_t sx = 0; sx < scale; sx++) {
                    s5l_lcd_pixel(x + (int)(col * scale + sx),
                                  y + (int)(row * scale + sy), fg);
                }
            }
        }
    }
}

void s5l_lcd_text(int x, int y, const char* text, uint16_t fg, uint16_t bg,
                  uint32_t scale) {
    uint32_t length = 0;
    while (text[length])
        length++;

    if (scale == 0)
        scale = 1;

    s5l_lcd_rect(x, y, (int)(length * 8u * scale), (int)(8u * scale), bg);

    for (uint32_t i = 0; i < length; i++) {
        draw_char(x + (int)(i * 8u * scale), y, (uint8_t)text[i], fg, scale);
    }
}

void s5l_lcd_hex(int x, int y, uint32_t value, uint16_t fg, uint16_t bg,
                 uint32_t scale) {
    static const char digits[] = "0123456789abcdef";
    char buffer[11];

    buffer[0] = '0';
    buffer[1] = 'x';
    for (int i = 0; i < 8; i++)
        buffer[2 + i] = digits[(value >> (28 - i * 4)) & 0xFu];
    buffer[10] = '\0';

    s5l_lcd_text(x, y, buffer, fg, bg, scale);
}
