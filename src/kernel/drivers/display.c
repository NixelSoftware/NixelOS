#include "../mutex.h"
#include "display.h"
#include "../mm.h"
#include "serial.h"
#include "../hal/video.h"

static uint32_t* backbuffer = (uint32_t*)0x00A00000;
static int resize_pending;
static text_rect_t render_clip = {0, 0, SCREEN_MAX_WIDTH, SCREEN_MAX_HEIGHT};
#define PRESENT_PAGES ((SCREEN_MAX_WIDTH * SCREEN_MAX_HEIGHT * 4u + PAGE_SIZE - 1u) / PAGE_SIZE)
static uint32_t present_pages[PRESENT_PAGES];
static int async_display, damage_pending;
static uint64_t damage_requested, last_present_log;

static uint64_t display_clock(void) {
    uint32_t flags = task_irq_save();
    uint64_t now = scheduler_clock();
    task_irq_restore(flags);
    return now;
}
static void present_sample(debug_present_sample_t* sample, unsigned index) {
    uint32_t flags = task_irq_save();
    uint64_t now = scheduler_clock();
    sample->wall[index] = now;
    sample->runtime[index] = scheduler_current_runtime(now);
    task_irq_restore(flags);
}
static int32_t damage_x, damage_y, damage_right, damage_bottom;
static int32_t present_cursor_x, present_cursor_y;
static const uint8_t (*present_cursor)[12];

/* Caller holds kernel_mutex; a single merged rectangle bounds queued work. */
static void queue_damage(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!damage_pending) {
        damage_requested = display_clock();
        damage_x = x; damage_y = y; damage_right = x + w; damage_bottom = y + h;
    } else {
        if (x < damage_x) damage_x = x;
        if (y < damage_y) damage_y = y;
        if (x + w > damage_right) damage_right = x + w;
        if (y + h > damage_bottom) damage_bottom = y + h;
    }
    damage_pending = 1;
}
static int can_queue(void) {
    if (!async_display || !scheduler_running()) return 0;
    uint32_t flags = task_irq_save();
    task_irq_restore(flags);
    return arch_irq_were_enabled(flags);
}
static uint32_t* snapshot_pixel(uint32_t pixel) {
    return (uint32_t*)present_pages[pixel / (PAGE_SIZE / 4u)] + pixel % (PAGE_SIZE / 4u);
}
static void copy_words(uint32_t* dest, const uint32_t* source, uint32_t count) {
    while (count--) *dest++ = *source++;
}
static void fill_words(uint32_t* dest, uint32_t color, uint32_t count) {
    while (count--) *dest++ = color;
}
static int words_equal(const uint32_t* a, const uint32_t* b, uint32_t count) {
    while (count--) if (*a++ != *b++) return 0;
    return 1;
}
/* The worker owns the retained image. Compare only ordinary RAM, then send
 * changed row spans to VRAM without holding the scene lock. */
#define SNAPSHOT_BAND_ROWS 8
static int present_valid;
static void snapshot_rows(int32_t x, int32_t y, int32_t right, int32_t bottom,
                          uint16_t* changed_left, uint16_t* changed_right) {
    uint32_t row_pixels[SCREEN_MAX_WIDTH];
    for (int32_t row = y; row < bottom; row++) {
        uint32_t* dest = row_pixels + x;
        const uint32_t* source = backbuffer + row * SCREEN_WIDTH + x;
        uint32_t count = right - x;
        copy_words(dest, source, count);
        int32_t cy = row - present_cursor_y;
        if (present_cursor && cy >= 0 && cy < 19) {
            for (int32_t cx = 0; cx < 12; cx++) {
                int32_t px = present_cursor_x + cx;
                uint8_t color = present_cursor[cy][cx];
                if (color && px >= x && px < right)
                    row_pixels[px] = color == 1 ? COLOR_BLACK : COLOR_WHITE;
            }
        }
        changed_left[row] = right;
        changed_right[row] = x;
        for (int32_t col = x; col < right;) {
            uint32_t pixel = row * SCREEN_WIDTH + col;
            uint32_t span = PAGE_SIZE / 4u - pixel % (PAGE_SIZE / 4u);
            if (span > 64u) span = 64u;
            if (span > (uint32_t)(right - col)) span = right - col;
            uint32_t* saved = snapshot_pixel(pixel);
            source = row_pixels + col;
            if (!present_valid || !words_equal(source, saved, span)) {
                copy_words(saved, source, span);
                if (changed_left[row] > col) changed_left[row] = col;
                changed_right[row] = col + span;
            }
            col += span;
        }
    }
}
static uint32_t present_changed_rows(int32_t y, int32_t bottom,
                                      const uint16_t* changed_left, const uint16_t* changed_right) {
    uint32_t copied_pixels = 0;
    for (int32_t row = y; row < bottom; row++) {
        int32_t col = changed_left[row], end = changed_right[row];
        if (col >= end) continue;
        copied_pixels += end - col;
        while (col < end) {
            uint32_t pixel = row * SCREEN_WIDTH + col;
            uint32_t count = PAGE_SIZE / 4u - pixel % (PAGE_SIZE / 4u);
            if (count > (uint32_t)(end - col)) count = end - col;
            const uint32_t* source = snapshot_pixel(pixel);
            video_write_span(col, row, source, count);
            col += count;
        }
    }
    return copied_pixels;
}
static void present_worker(void* arg) {
    (void)arg;
    uint16_t changed_left[SCREEN_MAX_HEIGHT], changed_right[SCREEN_MAX_HEIGHT];
    for (;;) {
        mutex_lock(&kernel_mutex);
        if (video_poll_resize()) {
            /* This worker is the only mode setter. No transfer or band snapshot
             * can be in flight while geometry and strides change. */
            damage_pending = 0;
            present_valid = 0;
            present_cursor = 0;
            resize_pending = 1;
            display_clear(COLOR_DESKTOP);
            queue_damage(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
        }
        if (!damage_pending) {
            mutex_unlock(&kernel_mutex);
            task_sleep_ms(1);
            continue;
        }
        int32_t x = damage_x, y = damage_y, right = damage_right, bottom = damage_bottom;
        uint64_t requested = damage_requested;
        debug_present_sample_t sample;
        sample.pixels = (uint32_t)(right - x) * (uint32_t)(bottom - y);
        sample.copied_pixels = 0;
        sample.max_lock_ns = 0;
        present_sample(&sample, 0);
        damage_pending = 0;
        /* New requests stay queued while we process this batch. Each band is
         * a consistent scene snapshot; writers can progress between bands. */
        for (int32_t band = y; band < bottom; band += SNAPSHOT_BAND_ROWS) {
            if (band != y) mutex_lock(&kernel_mutex);
            uint64_t locked_at = display_clock();
            int32_t end = band + SNAPSHOT_BAND_ROWS;
            if (end > bottom) end = bottom;
            snapshot_rows(x, band, right, end, changed_left, changed_right);
            uint64_t held = display_clock() - locked_at;
            if (held > sample.max_lock_ns) sample.max_lock_ns = held;
            if (end == bottom) present_sample(&sample, 1);
            mutex_unlock(&kernel_mutex);
        }
        present_sample(&sample, 2);
        sample.copied_pixels = present_changed_rows(y, bottom, changed_left, changed_right);
        video_present();
        present_valid = 1;
        present_sample(&sample, 3);
        debug_present_timing(requested, &sample, &last_present_log);
        task_sleep_ms(1);
    }
}

int display_start_async(void) {
    MUTEX_GUARD(kernel_mutex);
    if (async_display) return 0;
    uint32_t pages = 0;
    for (; pages < PRESENT_PAGES; pages++) {
        present_pages[pages] = paging_frame_alloc();
        if (!present_pages[pages]) break;
    }
    if (pages != PRESENT_PAGES || task_create_with_request(present_worker, 0, "display", 0, SCHED_INTERACTIVE_REQUEST_NS) < 0) {
        while (pages) paging_frame_free(present_pages[--pages]);
        return -1;
    }
    async_display = 1;
    queue_damage(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
    return 0;
}

void display_init(uint32_t lfb_addr, uint32_t bpp, uint32_t pitch) {
    MUTEX_GUARD(kernel_mutex);
    uint32_t buffer = paging_alloc_contiguous(PRESENT_PAGES);
    if (!buffer) { debug_print("[VIDEO] Cannot allocate desktop buffer\n"); return; }
    backbuffer = (uint32_t*)buffer;
    if (!video_init(lfb_addr, bpp, pitch)) return;
    display_clear(COLOR_DESKTOP);
    display_blit();
}

uint32_t* display_get_backbuffer(void) {
    return backbuffer;
}

text_rect_t display_clip(void) {
    return render_clip;
}
text_rect_t display_set_clip(text_rect_t clip) {
    text_rect_t previous = render_clip;
    render_clip = clip;
    return previous;
}
void display_reset_clip(void) {
    render_clip = (text_rect_t){0, 0, SCREEN_MAX_WIDTH, SCREEN_MAX_HEIGHT};
}

void display_clear(uint32_t color) {
    display_fill_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, color);
}

void display_put_pixel(int32_t x, int32_t y, uint32_t color) {
    MUTEX_GUARD(kernel_mutex);
    if (x < 0 || x >= SCREEN_WIDTH || y < 0 || y >= SCREEN_HEIGHT) return;
    if (x < render_clip.left || x >= render_clip.right ||
        y < render_clip.top || y >= render_clip.bottom) return;
    backbuffer[y * SCREEN_WIDTH + x] = color;
}

void display_fill_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    MUTEX_GUARD(kernel_mutex);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x >= SCREEN_WIDTH || y >= SCREEN_HEIGHT) return;
    if (w > SCREEN_WIDTH - x) w = SCREEN_WIDTH - x;
    if (h > SCREEN_HEIGHT - y) h = SCREEN_HEIGHT - y;
    if (x < render_clip.left) { w -= render_clip.left - x; x = render_clip.left; }
    if (y < render_clip.top) { h -= render_clip.top - y; y = render_clip.top; }
    if (w > render_clip.right - x) w = render_clip.right - x;
    if (h > render_clip.bottom - y) h = render_clip.bottom - y;
    if (w <= 0 || h <= 0) return;
    for (int row = 0; row < h; row++) {
        uint32_t* dest = backbuffer + (y + row) * SCREEN_WIDTH + x;
        fill_words(dest, color, (uint32_t)w);
    }
}

void display_cursor_hide(void) {
    MUTEX_GUARD(kernel_mutex);
    if (!present_cursor) return;
    int32_t x = present_cursor_x, y = present_cursor_y;
    present_cursor = 0;
    display_blit_rect(x, y, 12, 19);
}

void display_blit_rect(int32_t x, int32_t y, int32_t w, int32_t h) {
    MUTEX_GUARD(kernel_mutex);
    if (!video_get_framebuffer()) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_WIDTH)  w = SCREEN_WIDTH - x;
    if (y + h > SCREEN_HEIGHT) h = SCREEN_HEIGHT - y;
    if (w <= 0 || h <= 0) return;
    if (can_queue()) { queue_damage(x, y, w, h); return; }

    for (int row = 0; row < h; row++)
        video_write_span(x, y + row, backbuffer + (y + row) * SCREEN_WIDTH + x, w);
    video_present();
}

void display_blit_cursor_region(int32_t bx, int32_t by, int32_t bw, int32_t bh,
                               int32_t cur_x, int32_t cur_y,
                               const uint8_t sprite[19][12]) {
    MUTEX_GUARD(kernel_mutex);
    if (!video_get_framebuffer()) return;

    
    if (bx < 0) { bw += bx; bx = 0; }
    if (by < 0) { bh += by; by = 0; }
    if (bx + bw > SCREEN_WIDTH)  bw = SCREEN_WIDTH - bx;
    if (by + bh > SCREEN_HEIGHT) bh = SCREEN_HEIGHT - by;
    if (bw <= 0 || bh <= 0) return;
    if (can_queue()) {
        present_cursor_x = cur_x; present_cursor_y = cur_y; present_cursor = sprite;
        queue_damage(bx, by, bw, bh);
        return;
    }

    for (int r = 0; r < bh; r++) {
        int py = by + r;
        int sy = py - cur_y;

        for (int c = 0; c < bw; c++) {
            int px = bx + c;
            int sx = px - cur_x;

            uint32_t color;

            
            if (sx >= 0 && sx < 12 && sy >= 0 && sy < 19) {
                uint8_t sp = sprite[sy][sx];
                if (sp == 1) {
                    color = COLOR_BLACK;
                } else if (sp == 2) {
                    color = COLOR_WHITE;
                } else {
                    color = backbuffer[py * SCREEN_WIDTH + px];
                }
            } else {
                
                color = backbuffer[py * SCREEN_WIDTH + px];
            }

            
            video_write_span(px, py, &color, 1);
        }
    }
    video_present();
}

void display_blit(void) {
    MUTEX_GUARD(kernel_mutex);
    if (!video_get_framebuffer()) return;
    if (can_queue()) { queue_damage(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT); return; }

    display_blit_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT);
}

int display_take_resize(void) {
    MUTEX_GUARD(kernel_mutex);
    int changed = resize_pending;
    resize_pending = 0;
    return changed;
}
