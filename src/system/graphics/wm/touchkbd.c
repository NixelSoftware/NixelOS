#include "touchkbd.h"
#include "wm.h"
#include "theme.h"
#include "../../../kernel/drivers/display.h"
#include "../../../kernel/drivers/display/font.h"

#ifdef BOARD_IPHONE3G

#define KBD_KEY_H 40
#define KBD_KEY_W 30
#define KBD_GAP 2
#define KBD_ROWS 4
#define KBD_TOP (SCREEN_HEIGHT - (KBD_ROWS * KBD_KEY_H + (KBD_ROWS + 1) * KBD_GAP))

#define ROW0_X 1
#define ROW1_X 17
#define ROW2_X 44
#define SHIFT_X 2
#define SHIFT_W 40
#define BKSP_X 268
#define BKSP_W 50

static int visible;
static int shifted;
static int symbols;

static const char* const letter_rows[] = {
    "qwertyuiop",
    "asdfghjkl",
    "zxcvbnm"
};

static const char* const symbol_rows[] = {
    "1234567890",
    "/-._~|&$*",
    "':=><,\""
};

static int row_x(int row) {
    if (row == 0) return ROW0_X;
    if (row == 1) return ROW1_X;
    return ROW2_X;
}

static int row_columns(int row) {
    return row == 0 ? 10 : row == 1 ? 9 : 7;
}

static int key_x(int row, int col) {
    return row_x(row) + col * (KBD_KEY_W + KBD_GAP);
}

static int key_y(int row) {
    return KBD_TOP + KBD_GAP + row * (KBD_KEY_H + KBD_GAP);
}

static int text_width(const char* text) {
    int width = 0;
    while (text[width])
        width++;
    return width * 8;
}

static void center_text(int x, int y, int width, const char* text, uint32_t color) {
    int length = text_width(text);
    if (length > width)
        length = width;
    draw_string(x + (width - length) / 2, y + (KBD_KEY_H - 8) / 2,
                text, color);
}

static void draw_key(int x, int y, int width, const char* label, int active) {
    display_fill_rect(x, y, width, KBD_KEY_H,
                      active ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    display_fill_rect(x + 1, y + 1, width - 2, KBD_KEY_H - 2,
                      active ? COLOR_ACCENT : COLOR_SURFACE);
    center_text(x, y, width, label,
                active ? COLOR_MODERN_BG : COLOR_TEXT_PRIMARY);
}

static void draw_bottom_row(void) {
    int y = key_y(3);
    draw_key(2, y, 44, symbols ? "ABC" : "123", symbols);
    draw_key(48, y, 168, "Space", 0);
    draw_key(218, y, 48, "Enter", 0);
    draw_key(268, y, 50, "Hide", 0);
}

void touchkbd_show(void) {
    visible = 1;
    wm_invalidate();
}

void touchkbd_hide(void) {
    visible = 0;
    wm_invalidate();
}

int touchkbd_visible(void) {
    return visible;
}

int touchkbd_contains(int32_t x, int32_t y) {
    (void)x;
    return visible && y >= KBD_TOP && y < SCREEN_HEIGHT;
}

int touchkbd_top(void) {
    return KBD_TOP;
}

void touchkbd_draw(void) {
    if (!visible)
        return;

    display_fill_rect(0, KBD_TOP, SCREEN_WIDTH, SCREEN_HEIGHT - KBD_TOP,
                      COLOR_TASKBAR_BG);
    display_fill_rect(0, KBD_TOP, SCREEN_WIDTH, 1, COLOR_SURFACE_BORDER);

    const char* const* rows = symbols ? symbol_rows : letter_rows;
    for (int row = 0; row < 3; row++) {
        const char* text = rows[row];
        int count = row_columns(row);
        for (int col = 0; col < count; col++) {
            char label[2] = {text[col], 0};
            if (!symbols && shifted && label[0] >= 'a' && label[0] <= 'z')
                label[0] = (char)(label[0] - 'a' + 'A');
            draw_key(key_x(row, col), key_y(row), KBD_KEY_W, label, 0);
        }
    }

    if (!symbols)
        draw_key(SHIFT_X, key_y(2), SHIFT_W, "Shift", shifted);
    draw_key(BKSP_X, key_y(2), BKSP_W, "Bksp", 0);
    draw_bottom_row();
}

static int in_key(int32_t x, int32_t y, int kx, int ky, int width) {
    return x >= kx - 1 && x < kx + width + 1 &&
           y >= ky - 1 && y < ky + KBD_KEY_H + 1;
}

int touchkbd_tap(int32_t x, int32_t y) {
    if (!visible || y < KBD_TOP)
        return 0;

    const char* const* rows = symbols ? symbol_rows : letter_rows;
    for (int row = 0; row < 3; row++) {
        const char* text = rows[row];
        int count = row_columns(row);
        for (int col = 0; col < count; col++) {
            if (!in_key(x, y, key_x(row, col), key_y(row), KBD_KEY_W))
                continue;
            char c = text[col];
            if (!symbols && shifted && c >= 'a' && c <= 'z')
                c = (char)(c - 'a' + 'A');
            wm_inject_char(c);
            if (shifted) {
                shifted = 0;
                wm_invalidate();
            }
            return 1;
        }
    }

    int row_y = key_y(2);
    if (!symbols && in_key(x, y, SHIFT_X, row_y, SHIFT_W)) {
        shifted = !shifted;
        wm_invalidate();
        return 1;
    }
    if (in_key(x, y, BKSP_X, row_y, BKSP_W)) {
        wm_inject_char('\b');
        return 1;
    }

    row_y = key_y(3);
    if (in_key(x, y, 2, row_y, 44)) {
        symbols = !symbols;
        shifted = 0;
        wm_invalidate();
        return 1;
    }
    if (in_key(x, y, 48, row_y, 168)) {
        wm_inject_char(' ');
        return 1;
    }
    if (in_key(x, y, 218, row_y, 48)) {
        wm_inject_char('\n');
        return 1;
    }
    if (in_key(x, y, 268, row_y, 50)) {
        touchkbd_hide();
        return 1;
    }
    return 1;
}

#endif
