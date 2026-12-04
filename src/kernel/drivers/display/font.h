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