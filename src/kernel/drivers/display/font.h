#ifndef FONT_H
#define FONT_H

#include "../../types.h"
#include "../../../system/graphics/text_layout.h"

void draw_char(int32_t x, int32_t y, uint32_t codepoint, uint32_t color,
               uint8_t bg, uint32_t bg_color);

#define FONT_ACCENT_ACUTE 1
#define FONT_ACCENT_GRAVE 2
#define FONT_ACCENT_CIRCUMFLEX 3
#define FONT_ACCENT_TILDE 4
#define FONT_ACCENT_DIAERESIS 5
#define FONT_ACCENT_CEDILLA 6
#define FONT_ACCENT_RING 7
#define FONT_ACCENT_CARON 8
#define FONT_ACCENT_MACRON 9
#define FONT_ACCENT_BREVE 10
#define FONT_ACCENT_DOT 11
#define FONT_ACCENT_OGONEK 12
#define FONT_ACCENT_DACUTE 13
#define FONT_ACCENT_LAST FONT_ACCENT_DACUTE

/* 8x8 bitmap rows for a symbol or letter with no base+mark form, or NULL. */
const uint8_t* font_extra_glyph(uint32_t codepoint);
const uint8_t* font_resolve_glyph(uint32_t codepoint, uint32_t* base, uint8_t* mark, uint8_t* below);
int font_glyph_is_tall(uint32_t base, const uint8_t* extra);
int font_decompose(uint32_t codepoint, uint32_t* base, uint8_t* mark, uint8_t* below);
uint32_t font_compose(uint32_t base, uint8_t mark);
void font_draw_mark(int32_t x, int32_t y, int scale, uint8_t mark,
                    uint32_t color, uint8_t bg, uint32_t bg_color);
void draw_string(int32_t x, int32_t y, const char* str, uint32_t color);

/* WM callback scopes are serialized by kernel_mutex; nesting restores the
 * caller's bounds, including when a callback triggers a nested redraw. */
typedef struct { text_rect_t bounds; uint8_t active; } font_text_scope_t;
font_text_scope_t font_text_scope_begin(text_rect_t bounds);
void font_text_scope_end(font_text_scope_t previous);
text_rect_t font_text_bounds(void);
void draw_string_box(int32_t x, int32_t y, const char* text, uint32_t color,
                     text_rect_t bounds);

#endif