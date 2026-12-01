#ifndef SYSTEM_GRAPHICS_WM_H
#define SYSTEM_GRAPHICS_WM_H

#include "../../../kernel/os_api.h"
#include "../../user/window_api.h"
#include "../text_layout.h"

#define WM_MAX_WINDOWS 16
#if defined(BOARD_IPHONE3G) || defined(NIXEL_TOUCH_NO_TASKBAR)
#define WM_TASKBAR_HEIGHT 0
#else
#define WM_TASKBAR_HEIGHT 32
#endif
#define WM_TASKBAR_Y (SCREEN_HEIGHT - WM_TASKBAR_HEIGHT)

void wm_initialize(os_api_t* api, void (*invalidate)(void));
void wm_draw_native_frame(int32_t x, int32_t y, int32_t w, int32_t h,
                          const char* title, uint8_t focused);
Window* wm_get_window(int index);
int wm_register_window(Window* window);
void wm_unregister_window(Window* window);
void wm_bring_to_front(Window* window);
void wm_draw_windows(void);
void wm_draw_taskbar(uint8_t start_menu_open);
void wm_poll(void);
void wm_invalidate(void);
void wm_inject_char(char c);
void wm_inject_text(const char* text);
/* Schedule a repaint of one registered window's rectangle. */
void wm_invalidate_window(const Window* window);
/* Consume the area the next frame must repaint. */
text_rect_t wm_take_damage(void);
uint8_t wm_start_menu_is_open(void);
typedef struct {
    uint32_t frames, over_budget;
    uint64_t total_ns, max_ns;
} wm_render_stats_t;
/* Low-overhead counters for diagnosing renderer latency in a debugger. */
extern wm_render_stats_t wm_render_stats;
void wm_render_screen(void);
uint8_t wm_render_drag(void);
int32_t wm_user_window_create(const user_window_desc_t* description,
                              uint32_t owner_directory);
int32_t wm_user_window_draw(uint32_t handle, uint32_t owner_directory,
                            const user_window_draw_t* drawing,
                            const char* text, const uint8_t* image_data);
int32_t wm_user_window_poll(uint32_t handle, uint32_t owner_directory,
                            user_window_event_t* event);
int32_t wm_user_window_present(uint32_t handle, uint32_t owner_directory);
int32_t wm_user_window_close(uint32_t handle, uint32_t owner_directory);
void wm_user_close_address_space(uint32_t owner_directory);
void request_redraw(void);
void toggle_window(const char* title);

#endif
