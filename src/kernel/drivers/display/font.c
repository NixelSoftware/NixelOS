#include "../../mutex.h"
#include "font.h"
#include "../display.h"
#include "../../../system/graphics/fonts/font_8x8.h"

static text_rect_t text_bounds;
static uint8_t text_bounds_active;

text_rect_t font_text_bounds(void) {
    return text_bounds_active ? text_bounds : (text_rect_t){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
}
font_text_scope_t font_text_scope_begin(text_rect_t bounds) {
    font_text_scope_t previous = {text_bounds, text_bounds_active};
    text_bounds = bounds; text_bounds_active = 1;
    return previous;
}
void font_text_scope_end(font_text_scope_t previous) {
    text_bounds = previous.bounds; text_bounds_active = previous.active;
}

#define ACCENT_ACUTE FONT_ACCENT_ACUTE
#define ACCENT_GRAVE FONT_ACCENT_GRAVE
#define ACCENT_CIRCUMFLEX FONT_ACCENT_CIRCUMFLEX
#define ACCENT_TILDE FONT_ACCENT_TILDE
#define ACCENT_DIAERESIS FONT_ACCENT_DIAERESIS
#define ACCENT_CEDILLA FONT_ACCENT_CEDILLA
#define ACCENT_RING FONT_ACCENT_RING

static const uint8_t accent_bits[7][8] = {
    {0x30, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x0C, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x18, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x36, 0x6C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x66, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x18, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
    {0x3C, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00, 0x00}
};

typedef struct {
    uint32_t codepoint;
    uint8_t base, mark, below;
} accent_map_t;

static const accent_map_t accent_map[] = {
    {0x00C0, 'A', ACCENT_GRAVE, 0}, {0x00C1, 'A', ACCENT_ACUTE, 0},
    {0x00C2, 'A', ACCENT_CIRCUMFLEX, 0}, {0x00C3, 'A', ACCENT_TILDE, 0},
    {0x00C4, 'A', ACCENT_DIAERESIS, 0}, {0x00C5, 'A', ACCENT_RING, 0},
    {0x00C7, 'C', ACCENT_CEDILLA, 1},
    {0x00C8, 'E', ACCENT_GRAVE, 0}, {0x00C9, 'E', ACCENT_ACUTE, 0},
    {0x00CA, 'E', ACCENT_CIRCUMFLEX, 0}, {0x00CB, 'E', ACCENT_DIAERESIS, 0},
    {0x00CC, 'I', ACCENT_GRAVE, 0}, {0x00CD, 'I', ACCENT_ACUTE, 0},
    {0x00CE, 'I', ACCENT_CIRCUMFLEX, 0}, {0x00CF, 'I', ACCENT_DIAERESIS, 0},
    {0x00D1, 'N', ACCENT_TILDE, 0},
    {0x00D2, 'O', ACCENT_GRAVE, 0}, {0x00D3, 'O', ACCENT_ACUTE, 0},
    {0x00D4, 'O', ACCENT_CIRCUMFLEX, 0}, {0x00D5, 'O', ACCENT_TILDE, 0},
    {0x00D6, 'O', ACCENT_DIAERESIS, 0},
    {0x00D9, 'U', ACCENT_GRAVE, 0}, {0x00DA, 'U', ACCENT_ACUTE, 0},
    {0x00DB, 'U', ACCENT_CIRCUMFLEX, 0}, {0x00DC, 'U', ACCENT_DIAERESIS, 0},
    {0x00DD, 'Y', ACCENT_ACUTE, 0},
    {0x00E0, 'a', ACCENT_GRAVE, 0}, {0x00E1, 'a', ACCENT_ACUTE, 0},
    {0x00E2, 'a', ACCENT_CIRCUMFLEX, 0}, {0x00E3, 'a', ACCENT_TILDE, 0},
    {0x00E4, 'a', ACCENT_DIAERESIS, 0}, {0x00E5, 'a', ACCENT_RING, 0},
    {0x00E7, 'c', ACCENT_CEDILLA, 1},
    {0x00E8, 'e', ACCENT_GRAVE, 0}, {0x00E9, 'e', ACCENT_ACUTE, 0},
    {0x00EA, 'e', ACCENT_CIRCUMFLEX, 0}, {0x00EB, 'e', ACCENT_DIAERESIS, 0},
    {0x00EC, 'i', ACCENT_GRAVE, 0}, {0x00ED, 'i', ACCENT_ACUTE, 0},
    {0x00EE, 'i', ACCENT_CIRCUMFLEX, 0}, {0x00EF, 'i', ACCENT_DIAERESIS, 0},
    {0x00F1, 'n', ACCENT_TILDE, 0},
    {0x00F2, 'o', ACCENT_GRAVE, 0}, {0x00F3, 'o', ACCENT_ACUTE, 0},
    {0x00F4, 'o', ACCENT_CIRCUMFLEX, 0}, {0x00F5, 'o', ACCENT_TILDE, 0},
    {0x00F6, 'o', ACCENT_DIAERESIS, 0},
    {0x00F9, 'u', ACCENT_GRAVE, 0}, {0x00FA, 'u', ACCENT_ACUTE, 0},
    {0x00FB, 'u', ACCENT_CIRCUMFLEX, 0}, {0x00FC, 'u', ACCENT_DIAERESIS, 0},
    {0x00FD, 'y', ACCENT_ACUTE, 0}, {0x00FF, 'y', ACCENT_DIAERESIS, 0}
};

int font_decompose(uint32_t codepoint, uint32_t* base, uint8_t* mark, uint8_t* below) {
    for (unsigned i = 0; i < sizeof(accent_map) / sizeof(accent_map[0]); i++) {
        if (accent_map[i].codepoint != codepoint) continue;
        if (base) *base = accent_map[i].base;
        if (mark) *mark = accent_map[i].mark;
        if (below) *below = accent_map[i].below;
        return 1;
    }
    return 0;
}

uint32_t font_compose(uint32_t base, uint8_t mark) {
    for (unsigned i = 0; i < sizeof(accent_map) / sizeof(accent_map[0]); i++) {
        if (accent_map[i].base == base && accent_map[i].mark == mark)
            return accent_map[i].codepoint;
    }
    return 0;
}

void font_draw_mark(int32_t x, int32_t y, int scale, uint8_t mark,
                    uint32_t color, uint8_t bg, uint32_t bg_color) {
    (void)bg; (void)bg_color;
    if (mark < ACCENT_ACUTE || mark > ACCENT_RING || scale < 1) return;
    MUTEX_GUARD(kernel_mutex);
    uint32_t* buffer = display_get_backbuffer();
    if (!buffer) return;
    text_rect_t bounds = text_rect_intersect(font_text_bounds(), display_clip());
    const uint8_t* glyph = accent_bits[mark - 1];
    for (int row = 0; row < 8; row++) {
        for (int col = 0; col < 8; col++) {
            if (!(glyph[row] & (0x80 >> col))) continue;
            for (int dy = 0; dy < scale; dy++) {
                int64_t py = (int64_t)y + row * scale + dy;
                if (py < 0 || py >= SCREEN_HEIGHT || py < bounds.top || py >= bounds.bottom) continue;
                for (int dx = 0; dx < scale; dx++) {
                    int64_t px = (int64_t)x + col * scale + dx;
                    if (px < 0 || px >= SCREEN_WIDTH || px < bounds.left || px >= bounds.right) continue;
                    buffer[py * SCREEN_WIDTH + px] = color;
                }
            }
        }
    }
}

void draw_char(int32_t x, int32_t y, uint32_t codepoint, uint32_t color,
               uint8_t bg, uint32_t bg_color) {
    MUTEX_GUARD(kernel_mutex);
    uint32_t base = codepoint;
    uint8_t mark = 0, below = 0;
    if (codepoint >= 128 && !font_decompose(codepoint, &base, &mark, &below))
        base = '?';
    if (base >= 128) base = '?';
    uint32_t* buf = display_get_backbuffer();
    /* Clip only pixel writes: layout must not depend on the damaged area. */
    text_rect_t bounds = text_rect_intersect(font_text_bounds(), display_clip());
    for (int row = 0; row < 8; row++) {
        int64_t py = (int64_t)y + row;
        if (py < 0 || py >= SCREEN_HEIGHT || py < bounds.top || py >= bounds.bottom) continue;
        uint8_t row_bits = font_8x8[base][row];
        for (int col = 0; col < 8; col++) {
            int64_t px = (int64_t)x + col;
            if (px < 0 || px >= SCREEN_WIDTH || px < bounds.left || px >= bounds.right) continue;
            if (row_bits & (0x80 >> col)) buf[py * SCREEN_WIDTH + px] = color;
            else if (bg) buf[py * SCREEN_WIDTH + px] = bg_color;
        }
    }
    if (mark) {
        int32_t mark_y = below ? y + 7 : ((base >= 'A' && base <= 'Z') ? y - 2 : y);
        font_draw_mark(x, mark_y, 1, mark, color, bg, bg_color);
    }
}

static void string_glyph(void* context, int32_t x, int32_t y, uint32_t codepoint) {
    draw_char(x, y, codepoint, *(uint32_t*)context, 0, 0);
}
void draw_string(int32_t x, int32_t y, const char* str, uint32_t color) {
    MUTEX_GUARD(kernel_mutex);
    text_layout_draw(str, ~0u, x, y, font_text_bounds(), 8, 8, 10, string_glyph, &color);
}
void draw_string_box(int32_t x, int32_t y, const char* text, uint32_t color, text_rect_t bounds) {
    MUTEX_GUARD(kernel_mutex);
    text_rect_t parent = font_text_bounds();
    if (bounds.left < parent.left) bounds.left = parent.left;
    if (bounds.top < parent.top) bounds.top = parent.top;
    if (bounds.right > parent.right) bounds.right = parent.right;
    if (bounds.bottom > parent.bottom) bounds.bottom = parent.bottom;
    text_layout_draw(text, ~0u, x, y, bounds, 8, 8, 10, string_glyph, &color);
}
