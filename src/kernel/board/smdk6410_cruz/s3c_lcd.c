#include "types.h"
#include "s3c_lcd.h"
#include "font_8x8.h"

/*
 * S3C6410 FIMD. U-Boot already programs the panel (CLAA070MA0ACW, 800x600,
 * 32 bpp) and loads the mtd4 logo into a DRAM framebuffer, so we inherit the
 * live window-0 address if it is sane and only fall back to U-Boot's known
 * 0x57E00000 buffer otherwise.
 */
#define FIMD_BASE       0x77100000u
#define FIMD_REG(offset) (*(volatile uint32_t*)(FIMD_BASE + (offset)))

#define VIDCON0       0x0000u
#define VIDW00ADD0B0  0x00A0u
#define VIDW00ADD1B0  0x00A4u
#define VIDW00ADD2    0x00A8u
#define VIDOSD0A      0x0040u
#define VIDOSD0B      0x0044u
#define VIDOSD0C      0x0048u

#define VIDCON0_ENVID 0x1u

#define LCD_DEFAULT_FB 0x57E00000u
#define LCD_WIDTH      800u
#define LCD_HEIGHT     600u
#define LCD_BPP        4u

static uint32_t* framebuffer;
static uint32_t fb_base;
static uint32_t fb_width;
static uint32_t fb_height;

static int in_dram(uint32_t address) {
    return address >= 0x50000000u && address < 0x60000000u;
}

static void select_window(void) {
    uint32_t base = FIMD_REG(VIDW00ADD0B0);

    if (!in_dram(base))
        base = LCD_DEFAULT_FB;

    fb_base = base;
    fb_width = LCD_WIDTH;
    fb_height = LCD_HEIGHT;
}

void s3c_lcd_init(void) {
    select_window();
    framebuffer = (uint32_t*)fb_base;

    /* Keep U-Boot's timings; just make sure the channel is enabled. */
    FIMD_REG(VIDCON0) |= VIDCON0_ENVID;
}

uint32_t s3c_lcd_base(void) {
    return fb_base;
}

uint32_t s3c_lcd_width(void) {
    return fb_width;
}

uint32_t s3c_lcd_height(void) {
    return fb_height;
}

void s3c_lcd_pixel(int x, int y, uint32_t color) {
    if (x < 0 || y < 0 || (uint32_t)x >= fb_width || (uint32_t)y >= fb_height)
        return;
    framebuffer[(uint32_t)y * fb_width + (uint32_t)x] = color;
}

void s3c_lcd_rect(int x, int y, int width, int height, uint32_t color) {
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
        uint32_t* line = framebuffer + (uint32_t)row * fb_width;
        for (int col = x0; col < x1; col++)
            line[col] = color;
    }
}

void s3c_lcd_fill(uint32_t color) {
    s3c_lcd_rect(0, 0, (int)fb_width, (int)fb_height, color);
}

static void draw_char(int x, int y, uint8_t ch, uint32_t fg, uint32_t scale) {
    const uint8_t* glyph = font_8x8[ch & 0x7Fu];

    for (uint32_t row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (uint32_t col = 0; col < 8; col++) {
            if (!(bits & (0x80u >> col)))
                continue;
            for (uint32_t sy = 0; sy < scale; sy++) {
                for (uint32_t sx = 0; sx < scale; sx++) {
                    s3c_lcd_pixel(x + (int)(col * scale + sx),
                                  y + (int)(row * scale + sy), fg);
                }
            }
        }
    }
}

void s3c_lcd_text(int x, int y, const char* text, uint32_t fg, uint32_t bg,
                  uint32_t scale) {
    uint32_t length = 0;
    while (text[length])
        length++;

    if (scale == 0)
        scale = 1;

    s3c_lcd_rect(x, y, (int)(length * 8u * scale), (int)(8u * scale), bg);

    for (uint32_t i = 0; i < length; i++)
        draw_char(x + (int)(i * 8u * scale), y, (uint8_t)text[i], fg, scale);
}

void s3c_lcd_hex(int x, int y, uint32_t value, uint32_t fg, uint32_t bg,
                 uint32_t scale) {
    static const char digits[] = "0123456789abcdef";
    char buffer[11];

    buffer[0] = '0';
    buffer[1] = 'x';
    for (int i = 0; i < 8; i++)
        buffer[2 + i] = digits[(value >> (28 - i * 4)) & 0xFu];
    buffer[10] = '\0';

    s3c_lcd_text(x, y, buffer, fg, bg, scale);
}
