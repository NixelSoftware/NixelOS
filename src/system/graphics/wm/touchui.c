#include "touchui.h"
#include "theme.h"
#include "wm.h"
#include "../terminal/terminal.h"
#include "../settings/settings.h"
#include "../dialog/shutdown.h"
#include "../../../kernel/drivers/rtc.h"
#include "../fonts/font_8x8.h"

#ifdef BOARD_IPHONE3G
extern int s5l_battery_percent(void);
#endif

#define TOUCH_MARGIN 12
#define TOUCH_GAP 8
#ifdef BOARD_IPHONE3G
#define TOUCH_STATUS_H 24
#define TOUCH_GRID_TOP (TOUCH_STATUS_H + TOUCH_MARGIN)
#else
#define TOUCH_STATUS_H 40
#define TOUCH_GRID_TOP 48
#endif
#define TOUCH_TILE_H 74
#define TOUCH_ROW_GAP 8
#define TOUCH_PAGE_H 28

enum {
    ACT_TERMINAL = 1,
    ACT_APP,
    ACT_SETTINGS,
    ACT_NETWORK,
    ACT_POWER
};

typedef struct {
    const char* label;
    char glyph;
    uint32_t accent;
    uint8_t action;
    const char* app;
} touch_app_t;

static const touch_app_t page0[] = {
    { "Terminal", '>', 0x001F6FEB, ACT_TERMINAL, 0 },
    { "Files",    'F', 0x00D29922, ACT_APP,      "files.bin" },
    { "Settings", 'S', 0x008AADF4, ACT_SETTINGS, 0 },
    { "Chess",    'C', 0x00A6DA95, ACT_APP,      "chess.bin" },
    { "Mines",    'M', 0x00ED8796, ACT_APP,      "mines.bin" },
    { "Calc",     '+', 0x00EED49F, ACT_APP,      "calc.bin" },
    { "SysDiag",  'T', 0x00C6A0F6, ACT_APP,      "sysdiag.bin" },
    { "Power",    'P', 0x00ED8796, ACT_POWER,    0 },
};

static const touch_app_t page1[] = {
    { "Hexview",  'H', 0x008AADF4, ACT_APP,      "hexview.bin" },
    { "Tasks",    'T', 0x00A6DA95, ACT_APP,      "taskmgr.bin" },
    { "Network",  'N', 0x001F6FEB, ACT_NETWORK,  0 },
    { "LSPCI",    'L', 0x00D29922, ACT_APP,      "lspci.bin" },
    { "Demo3D",   'D', 0x00C6A0F6, ACT_APP,      "demo3d.bin" },
    { "SetWall",  'W', 0x00EED49F, ACT_APP,      "setwall.bin" },
    { "SysInfo",  'I', 0x008AADF4, ACT_APP,      "sysdiag.bin" },
    { "Shutdown", 'O', 0x00ED8796, ACT_POWER,    0 },
};

static const touch_app_t* const pages[] = { page0, page1 };
static const int page_counts[] = { 8, 8 };
#define TOUCH_PAGE_COUNT 2

static os_api_t* touch_api;
static int touch_page;

uint8_t touchui_active(void) {
    return screen_width > 0 && screen_width <= 512;
}

void touchui_init(os_api_t* api) {
    touch_api = api;
    touch_page = 0;
}

static void draw_glyph(int32_t x, int32_t y, char ch, uint32_t color, int scale) {
    const uint8_t* glyph = font_8x8[(uint8_t)ch & 0x7Fu];

    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80u >> col))
                touch_api->graphics.fill_rect(x + col * scale, y + row * scale,
                                              scale, scale, color);
        }
    }
}

static void show_launch_error(const char* label) {
    if (touch_api && touch_api->windows.show_info_dialog)
        touch_api->windows.show_info_dialog("Cannot launch", label);
}

static void launch(const touch_app_t* app) {
    if (!app || !touch_api) return;

    switch (app->action) {
        case ACT_TERMINAL:
            if (terminal_launch() < 0) show_launch_error("Terminal");
            break;
        case ACT_APP:
            if (!touch_api->shell.launch_app ||
                touch_api->shell.launch_app(app->app, "") < 0)
                show_launch_error(app->label);
            break;
        case ACT_SETTINGS:
            settings_open(0);
            break;
        case ACT_NETWORK:
            settings_open(1);
            break;
        case ACT_POWER:
            if (shutdown_dialog_open() < 0) show_launch_error("Power");
            break;
    }
}

static int tile_width(void) {
    return (SCREEN_WIDTH - TOUCH_MARGIN * 2 - TOUCH_GAP) / 2;
}

static int tile_x(int col) {
    return TOUCH_MARGIN + col * (tile_width() + TOUCH_GAP);
}

static int tile_y(int row) {
    return TOUCH_GRID_TOP + row * (TOUCH_TILE_H + TOUCH_ROW_GAP);
}

static void draw_tile(const touch_app_t* app, int x, int y) {
    int w = tile_width();

    touch_api->graphics.fill_rect(x, y, w, TOUCH_TILE_H, COLOR_SURFACE_BORDER);
    touch_api->graphics.fill_rect(x + 1, y + 1, w - 2, TOUCH_TILE_H - 2, COLOR_SURFACE);
    touch_api->graphics.fill_rect(x + 10, y + 8, 40, 40, app->accent);
    draw_glyph(x + 18, y + 16, app->glyph, 0x00FFFFFFu, 3);
    touch_api->graphics.draw_string(x + 10, y + 54, app->label,
                                    COLOR_TEXT_PRIMARY);
}

#ifdef BOARD_IPHONE3G
static void draw_battery(void) {
    int percent = s5l_battery_percent();
    char text[5];
    int length = 0;

    if (percent < 0) {
        text[length++] = '-';
        text[length++] = '-';
    } else {
        if (percent >= 100) {
            text[length++] = '1';
            text[length++] = '0';
            text[length++] = '0';
        } else {
            text[length++] = (char)('0' + percent / 10);
            text[length++] = (char)('0' + percent % 10);
        }
        text[length++] = '%';
    }
    text[length] = 0;

    uint32_t color = 0x00A6DA95;
    if (percent < 0)
        color = COLOR_TEXT_MUTED;
    else if (percent <= 20)
        color = 0x00ED8796;
    else if (percent <= 50)
        color = 0x00EED49F;

    int icon_x = SCREEN_WIDTH - 28;
    int icon_y = 6;

    touch_api->graphics.fill_rect(icon_x, icon_y, 24, 12, COLOR_TEXT_MUTED);
    touch_api->graphics.fill_rect(icon_x + 1, icon_y + 1, 22, 10, 0x000F1520);
    touch_api->graphics.fill_rect(icon_x + 24, icon_y + 3, 2, 6, COLOR_TEXT_MUTED);
    if (percent >= 0) {
        int fill = percent * 20 / 100;
        if (fill < 1)
            fill = 1;
        touch_api->graphics.fill_rect(icon_x + 2, icon_y + 2, fill, 8, color);
    }
    touch_api->graphics.draw_string(icon_x - 8 - length * 8, icon_y + 2,
                                    text, color);
}
#endif

static void draw_status(void) {
    char time[6];
    rtc_format_time_hm(time);

    touch_api->graphics.fill_rect(0, 0, SCREEN_WIDTH, TOUCH_STATUS_H, 0x000F1520);
    touch_api->graphics.fill_rect(0, TOUCH_STATUS_H - 1, SCREEN_WIDTH, 1,
                                  COLOR_SURFACE_BORDER);
#ifdef BOARD_IPHONE3G
    touch_api->graphics.draw_string(12, 8, time, COLOR_TEXT_PRIMARY);
    draw_battery();
#else
    touch_api->graphics.draw_string(12, 10, "NixelOS", COLOR_TEXT_PRIMARY);
    touch_api->graphics.draw_string(12, 23, "touch", COLOR_TEXT_MUTED);
    touch_api->graphics.draw_string(SCREEN_WIDTH - 56, 10, time,
                                    COLOR_TEXT_PRIMARY);
#endif
}


static void draw_pager(void) {
    int y = WM_TASKBAR_Y - 32;
    int left_x = TOUCH_MARGIN;
    int right_x = SCREEN_WIDTH - TOUCH_MARGIN - 44;

    touch_api->graphics.fill_rect(left_x, y, 44, TOUCH_PAGE_H,
        touch_page > 0 ? COLOR_TASKBAR_ITEM : COLOR_TASKBAR_BG);
    touch_api->graphics.fill_rect(right_x, y, 44, TOUCH_PAGE_H,
        touch_page + 1 < TOUCH_PAGE_COUNT ? COLOR_TASKBAR_ITEM : COLOR_TASKBAR_BG);
    draw_glyph(left_x + 16, y + 6, '<',
               touch_page > 0 ? COLOR_TEXT_PRIMARY : COLOR_TEXT_MUTED, 2);
    draw_glyph(right_x + 20, y + 6, '>',
               touch_page + 1 < TOUCH_PAGE_COUNT ? COLOR_TEXT_PRIMARY : COLOR_TEXT_MUTED, 2);

    for (int i = 0; i < TOUCH_PAGE_COUNT; i++) {
        int dot_x = SCREEN_WIDTH / 2 - (TOUCH_PAGE_COUNT * 10) / 2 + i * 10;
        touch_api->graphics.fill_rect(dot_x, y + 10, 6, 6,
            i == touch_page ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    }
}

void touchui_draw(void) {
    if (!touch_api || !touchui_active()) return;

    touch_api->graphics.fill_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT,
                                  COLOR_MODERN_BG);
    draw_status();

    const touch_app_t* apps = pages[touch_page];
    int count = page_counts[touch_page];
    for (int i = 0; i < count; i++) {
        draw_tile(&apps[i], tile_x(i % 2), tile_y(i / 2));
    }
    draw_pager();
}

uint8_t touchui_tap(int32_t x, int32_t y) {
    if (!touch_api || !touchui_active()) return 0;
    if (x < 0 || y < 0 || x >= SCREEN_WIDTH || y >= WM_TASKBAR_Y) return 0;

    if (y >= WM_TASKBAR_Y - 36) {
        if (x >= TOUCH_MARGIN && x < TOUCH_MARGIN + 44) {
            if (touch_page > 0) touch_page--;
        } else if (x >= SCREEN_WIDTH - TOUCH_MARGIN - 44 &&
                   x < SCREEN_WIDTH - TOUCH_MARGIN) {
            if (touch_page + 1 < TOUCH_PAGE_COUNT) touch_page++;
        }
        return 1;
    }

    if (y < TOUCH_STATUS_H) return 1;

    const touch_app_t* apps = pages[touch_page];
    int count = page_counts[touch_page];
    for (int i = 0; i < count; i++) {
        int tx = tile_x(i % 2);
        int ty = tile_y(i / 2);
        if (x >= tx && x < tx + tile_width() &&
            y >= ty && y < ty + TOUCH_TILE_H) {
            launch(&apps[i]);
            return 1;
        }
    }
    return 1;
}
