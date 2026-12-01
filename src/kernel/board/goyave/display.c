#include "display.h"
#include "board.h"
#include "font_8x8.h"

goyave_display_t goyave_display;

static uint32_t expand565(uint16_t color)
{
    uint32_t r = (color >> 11) & 0x1Fu;
    uint32_t g = (color >> 5) & 0x3Fu;
    uint32_t b = color & 0x1Fu;

    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

uint32_t goyave_dispc_read(uint32_t offset)
{
    return *(volatile uint32_t *)(GOYAVE_DISPC_BASE + offset);
}

static void dispc_write(uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(GOYAVE_DISPC_BASE + offset) = value;
}

void goyave_display_init(void)
{
    uint32_t ctrl;

    dispc_write(0x40, 0x0255);
    dispc_write(0x54, 0xFF);
    dispc_write(0x48, (GOYAVE_PANEL_HEIGHT << 16) | GOYAVE_PANEL_WIDTH);
    dispc_write(0x04, (GOYAVE_PANEL_HEIGHT << 16) | GOYAVE_PANEL_WIDTH);
    dispc_write(0x4C, GOYAVE_PANEL_WIDTH);
    dispc_write(0x50, 0);
    dispc_write(0x20, 0);
    dispc_write(0x44, GOYAVE_FB_FALLBACK);
    dispc_write(0x80, goyave_dispc_read(0x80) | 0x20);
    dispc_write(0x00, goyave_dispc_read(0x00) | 0x10);

    ctrl = 0x0255;

    goyave_display.base = GOYAVE_FB_FALLBACK;
    goyave_display.width = GOYAVE_PANEL_WIDTH;
    goyave_display.height = GOYAVE_PANEL_HEIGHT;
    goyave_display.pitch = GOYAVE_PANEL_WIDTH;
    goyave_display.bpp = 16;
    goyave_display.ctrl = ctrl;
    goyave_display.layer = 1;
    goyave_display.fb16 = (volatile uint16_t *)GOYAVE_FB_FALLBACK;
    goyave_display.fb32 = (volatile uint32_t *)GOYAVE_FB_FALLBACK;
}

uint16_t goyave_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r >> 3) << 11) |
                      ((uint16_t)(g >> 2) << 5) |
                      (uint16_t)(b >> 3));
}

void goyave_display_rect(int x, int y, int width, int height, uint16_t color)
{
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + width;
    int y1 = y + height;
    int px;
    int py;

    if (x1 > (int)goyave_display.width) {
        x1 = (int)goyave_display.width;
    }
    if (y1 > (int)goyave_display.height) {
        y1 = (int)goyave_display.height;
    }
    if (x0 >= x1 || y0 >= y1) {
        return;
    }

    if (goyave_display.bpp == 32) {
        uint32_t value = expand565(color);
        for (py = y0; py < y1; py++) {
            volatile uint32_t *row =
                goyave_display.fb32 + (uint32_t)py * goyave_display.pitch;
            for (px = x0; px < x1; px++) {
                row[px] = value;
            }
        }
    } else {
        for (py = y0; py < y1; py++) {
            volatile uint16_t *row =
                goyave_display.fb16 + (uint32_t)py * goyave_display.pitch;
            for (px = x0; px < x1; px++) {
                row[px] = color;
            }
        }
    }
}

void goyave_display_clear(uint16_t color)
{
    goyave_display_rect(0, 0, (int)goyave_display.width,
                        (int)goyave_display.height, color);
}

void goyave_display_text(int x, int y, const char *text, uint16_t color,
                         uint16_t bg, int scale)
{
    int length = 0;
    int i;

    if (scale < 1) {
        scale = 1;
    }
    while (text[length] != '\0') {
        length++;
    }

    goyave_display_rect(x, y, length * 8 * scale, 8 * scale, bg);

    for (i = 0; i < length; i++) {
        const uint8_t *glyph = font_8x8[(uint8_t)text[i] & 0x7F];
        int cx = x + i * 8 * scale;
        int ry;

        for (ry = 0; ry < 8; ry++) {
            uint8_t bits = glyph[ry];
            int rx;

            for (rx = 0; rx < 8; rx++) {
                if (bits & (0x80u >> rx)) {
                    goyave_display_rect(cx + rx * scale, y + ry * scale,
                                        scale, scale, color);
                }
            }
        }
    }
}

void goyave_display_hex(int x, int y, uint32_t value, uint16_t color,
                        uint16_t bg, int scale)
{
    static const char digits[] = "0123456789ABCDEF";
    char buffer[11];
    int shift;

    buffer[0] = '0';
    buffer[1] = 'x';
    for (shift = 28; shift >= 0; shift -= 4) {
        buffer[2 + (28 - shift) / 4] = digits[(value >> shift) & 0xFu];
    }
    buffer[10] = '\0';

    goyave_display_text(x, y, buffer, color, bg, scale);
}
