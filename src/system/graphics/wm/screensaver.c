#include "screensaver.h"
#include "../../../kernel/drivers/display.h"
#include "../../../kernel/drivers/display/font.h"
#include "../../../kernel/drivers/rtc.h"
#include "../../../kernel/fs.h"
#include "../../../kernel/scheduler.h"
#include "../fonts/univers85ebo_16.h"

#define SCREENSAVER_CONFIG "/.config/desktop/screensaver"
#define NS_PER_SEC 1000000000ull
#define NS_PER_MS  1000000ull
#define DISMISS_GRACE_NS (600ull * NS_PER_MS)
#define ANIM_STEP_NS (16ull * NS_PER_MS)

#define STYLE_BOUNCE 0
#define STYLE_STARS  1
#define STYLE_CLOCK  2
#define STYLE_PIPES  3
#define STYLE_COUNT  4

#define STAR_COUNT 120
#define PIPE_SNAKES 6
#define PIPE_SEGMENTS 60
#define PIPE_STEP 900
#define PIPE_CAMERA 8000
#define PIPE_RADIUS 210
#define PIPE_GROW_NS (130ull * NS_PER_MS)
#define PIPE_BOUND 3500
#define PIPE_Y_BOUND 2600

typedef struct {
    int32_t x0, y0, z0, x1, y1, z1;
    uint8_t axis;
} pipe_segment_t;

typedef struct {
    pipe_segment_t segments[PIPE_SEGMENTS];
    int head, count;
    int32_t x, y, z;
    uint8_t dir;
    uint32_t color;
    uint64_t growth_ns;
} pipe_snake_t;

static int timeout_seconds = 300;
static int style = STYLE_BOUNCE;
static int active;
static uint64_t last_activity_ns;
static uint64_t activated_ns;
static uint64_t anim_last_ns;

static int16_t star_x[STAR_COUNT], star_y[STAR_COUNT];
static int16_t star_z[STAR_COUNT];
static uint32_t random_state = 0x9E3779B9u;

static pipe_snake_t pipe_snakes[PIPE_SNAKES];
static uint32_t* pipe_buffer;

/* Q15 sine table, one entry per 1/64 turn. */
static const int16_t pipe_sine[64] = {
    0, 3212, 6393, 9512, 12539, 15446, 18204, 20787,
    23170, 25329, 27245, 28898, 30273, 31356, 32137, 32609,
    32767, 32609, 32137, 31356, 30273, 28898, 27245, 25329,
    23170, 20787, 18204, 15446, 12539, 9512, 6393, 3212,
    0, -3212, -6393, -9512, -12539, -15446, -18204, -20787,
    -23170, -25329, -27245, -28898, -30273, -31356, -32137, -32609,
    -32767, -32609, -32137, -31356, -30273, -28898, -27245, -25329,
    -23170, -20787, -18204, -15446, -12539, -9512, -6393, -3212
};

/* 12 degree downward tilt, Q15. */
#define PIPE_TILT_SIN 6812
#define PIPE_TILT_COS 32048

static const int8_t pipe_dx[6] = {1, -1, 0, 0, 0, 0};
static const int8_t pipe_dy[6] = {0, 0, 1, -1, 0, 0};
static const int8_t pipe_dz[6] = {0, 0, 0, 0, 1, -1};

static uint32_t random_u32(void) {
    random_state = random_state * 1664525u + 1013904223u;
    return random_state;
}

static int parse_int(const char** cursor) {
    const char* p = *cursor;
    while (*p == ' ' || *p == '\t') p++;
    int negative = 0;
    if (*p == '-') { negative = 1; p++; }
    int value = 0, digits = 0;
    while (*p >= '0' && *p <= '9') {
        value = value * 10 + (*p++ - '0');
        if (++digits > 8) break;
    }
    if (!digits) return -1;
    *cursor = p;
    return negative ? -value : value;
}

static void format_int(char* out, int value) {
    char digits[12];
    int count = 0;
    if (value < 0) { *out++ = '-'; value = -value; }
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) *out++ = digits[--count];
    *out = 0;
}

static int save_config(void) {
    char path[FS_MAX_PATH];
    if (!fs_home_path(SCREENSAVER_CONFIG, path)) return 0;
    char text[32];
    char* p = text;
    char number[12];
    format_int(number, timeout_seconds);
    for (int i = 0; number[i]; i++) *p++ = number[i];
    *p++ = ' ';
    format_int(number, style);
    for (int i = 0; number[i]; i++) *p++ = number[i];
    *p++ = '\n';
    return fs_write_file(path, (const uint8_t*)text, (uint32_t)(p - text)) ==
        (int)(p - text);
}

static void seed_stars(void) {
    for (int i = 0; i < STAR_COUNT; i++) {
        star_x[i] = (int16_t)((int)(random_u32() % 4096u) - 2048);
        star_y[i] = (int16_t)((int)(random_u32() % 4096u) - 2048);
        star_z[i] = (int16_t)(128 + (int)(random_u32() % 1920u));
    }
}

static int pipe_inside(int32_t x, int32_t y, int32_t z) {
    return x >= -PIPE_BOUND && x <= PIPE_BOUND &&
           y >= -PIPE_Y_BOUND && y <= PIPE_Y_BOUND &&
           z >= -PIPE_BOUND && z <= PIPE_BOUND;
}

static void pipe_restart_snake(pipe_snake_t* snake) {
    snake->count = 0;
    snake->head = 0;
    snake->x = (int32_t)(random_u32() % 5001u) - 2500;
    snake->y = (int32_t)(random_u32() % 2001u) - 1000;
    snake->z = (int32_t)(random_u32() % 3001u) - 1500;
    snake->dir = (uint8_t)(random_u32() & 3u);
}

static void pipe_add_segment(pipe_snake_t* snake) {
    int32_t nx = snake->x + (int32_t)pipe_dx[snake->dir] * PIPE_STEP;
    int32_t ny = snake->y + (int32_t)pipe_dy[snake->dir] * PIPE_STEP;
    int32_t nz = snake->z + (int32_t)pipe_dz[snake->dir] * PIPE_STEP;

    /* Most steps run straight; the rest turn 90 degrees. Never reverse. */
    if ((random_u32() % 100u) < 34u || !pipe_inside(nx, ny, nz)) {
        uint8_t options[4];
        int option_count = 0;
        uint8_t reverse = snake->dir ^ 1;
        for (uint8_t direction = 0; direction < 6; direction++) {
            if (direction == snake->dir || direction == reverse) continue;
            int32_t tx = snake->x + (int32_t)pipe_dx[direction] * PIPE_STEP;
            int32_t ty = snake->y + (int32_t)pipe_dy[direction] * PIPE_STEP;
            int32_t tz = snake->z + (int32_t)pipe_dz[direction] * PIPE_STEP;
            if (pipe_inside(tx, ty, tz)) options[option_count++] = direction;
        }
        if (option_count) {
            snake->dir = options[random_u32() % (uint32_t)option_count];
            nx = snake->x + (int32_t)pipe_dx[snake->dir] * PIPE_STEP;
            ny = snake->y + (int32_t)pipe_dy[snake->dir] * PIPE_STEP;
            nz = snake->z + (int32_t)pipe_dz[snake->dir] * PIPE_STEP;
        } else if (!pipe_inside(nx, ny, nz)) {
            pipe_restart_snake(snake);
            return;
        }
    }

    pipe_segment_t* segment = &snake->segments[snake->head];
    segment->x0 = snake->x; segment->y0 = snake->y; segment->z0 = snake->z;
    segment->x1 = nx;       segment->y1 = ny;       segment->z1 = nz;
    segment->axis = snake->dir;
    snake->head = (snake->head + 1) % PIPE_SEGMENTS;
    if (snake->count < PIPE_SEGMENTS) snake->count++;
    snake->x = nx; snake->y = ny; snake->z = nz;
}

static void pipe_seed(void) {
    static const uint32_t palette[PIPE_SNAKES] = {
        0x00E8EBF4, /* white  */
        0x00E8EBF4, /* white  */
        0x0026C96A, /* green  */
        0x00E6C227, /* yellow */
        0x00E2453C, /* red    */
        0x00E8EBF4  /* white  */
    };
    uint64_t now = scheduler_clock();
    for (int i = 0; i < PIPE_SNAKES; i++) {
        pipe_snake_t* snake = &pipe_snakes[i];
        pipe_restart_snake(snake);
        snake->color = palette[i];
        for (int j = 0; j < 38; j++) pipe_add_segment(snake);
        snake->growth_ns = now + (uint64_t)(random_u32() % 90u) * NS_PER_MS;
    }
}

void screensaver_init(void) {
    active = 0;
    anim_last_ns = last_activity_ns = scheduler_clock();

    char path[FS_MAX_PATH];
    if (fs_home_path(SCREENSAVER_CONFIG, path)) {
        char buffer[48];
        int count = fs_read_file(path, (uint8_t*)buffer, sizeof(buffer) - 1);
        if (count > 0) {
            buffer[count] = 0;
            const char* p = buffer;
            int stored_timeout = parse_int(&p);
            int stored_style = parse_int(&p);
            if (stored_timeout >= 0 && stored_timeout <= 86400) timeout_seconds = stored_timeout;
            if (stored_style >= 0 && stored_style < STYLE_COUNT) style = stored_style;
        }
    }
    seed_stars();
    pipe_seed();
}

void screensaver_touch_input(void) {
    last_activity_ns = scheduler_clock();
}

int screensaver_active(void) { return active; }

int screensaver_can_dismiss(uint64_t now_ns) {
    return active && now_ns - activated_ns >= DISMISS_GRACE_NS;
}

void screensaver_activate(void) {
    active = 1;
    activated_ns = anim_last_ns = scheduler_clock();
    if (style == STYLE_PIPES) pipe_seed();
}

void screensaver_dismiss(void) {
    active = 0;
    last_activity_ns = scheduler_clock();
}

int screensaver_timeout(void) { return timeout_seconds; }
int screensaver_style(void) { return style; }

int screensaver_set_timeout(int seconds) {
    if (seconds < 0 || seconds > 86400) return 0;
    timeout_seconds = seconds;
    last_activity_ns = scheduler_clock();
    return save_config();
}

int screensaver_set_style(int new_style) {
    if (new_style < 0 || new_style >= STYLE_COUNT) return 0;
    style = new_style;
    seed_stars();
    if (style == STYLE_PIPES) pipe_seed();
    return save_config();
}

static int triangle(uint32_t value, int span) {
    if (span <= 0) return 0;
    uint32_t period = (uint32_t)span * 2u;
    uint32_t position = value % period;
    return position <= (uint32_t)span ? (int)position : (int)(period - position);
}

static int text_width(const char* text, int scale) {
    int count = 0;
    while (text[count]) count++;
    return count * 16 * scale;
}

/* The 16 px font has no scaling support, so paint its glyph bits at an
 * integer scale straight into the backbuffer. */
static void scaled_text(const char* text, int32_t x, int32_t y, int scale,
                        uint32_t color) {
    uint32_t* screen = display_get_backbuffer();
    if (!screen) return;
    int32_t pen = x;
    for (const unsigned char* p = (const unsigned char*)text; *p; p++) {
        unsigned ch = *p;
        if (ch < UNIVERS16_START_CHAR || ch > UNIVERS16_END_CHAR) ch = '?';
        const uint16_t* glyph = univers85ebo_16[ch - UNIVERS16_START_CHAR];
        for (int row = 0; row < 16; row++) {
            uint16_t bits = glyph[row];
            for (int col = 0; col < 16; col++) {
                if (!(bits & (0x8000 >> col))) continue;
                for (int dy = 0; dy < scale; dy++) {
                    int32_t py = y + row * scale + dy;
                    if (py < 0 || py >= SCREEN_HEIGHT) continue;
                    for (int dx = 0; dx < scale; dx++) {
                        int32_t px = pen + col * scale + dx;
                        if (px < 0 || px >= SCREEN_WIDTH) continue;
                        screen[py * SCREEN_WIDTH + px] = color;
                    }
                }
            }
        }
        pen += 16 * scale;
    }
}

static void centered_text(const char* text, int32_t y, int scale, uint32_t color) {
    int width = text_width(text, scale);
    int32_t x = (SCREEN_WIDTH - width) / 2;
    if (x < 0) x = 0;
    scaled_text(text, x, y, scale, color);
}

static void draw_background(void) {
    for (int32_t y = 0; y < SCREEN_HEIGHT; y += 4) {
        uint32_t shade = (uint32_t)((y * 44) / (SCREEN_HEIGHT ? SCREEN_HEIGHT : 1));
        uint32_t color = (shade << 16) | ((shade / 2) << 8) | (shade + 8);
        display_fill_rect(0, y, SCREEN_WIDTH, 4, color);
    }
}

static void draw_hint(void) {
    const char* hint = "move the mouse or press a key";
    int width = 0;
    while (hint[width]) width++;
    int32_t x = (SCREEN_WIDTH - width * 8) / 2;
    if (x < 4) x = 4;
    draw_string(x, SCREEN_HEIGHT - 24, hint, 0x00333F5C);
}

static void draw_bounce(uint64_t now_ns) {
    static const uint32_t colors[] = {
        0x008AADF4, 0x00A6DA95, 0x00EED49F, 0x00F5BDE6, 0x00ED8796, 0x0091D7E3
    };
    int scale = SCREEN_WIDTH >= 480 ? 2 : 1;
    int box_width = text_width("NixelOS", scale) + 32;
    int box_height = 16 * scale + 32;
    if (box_width > SCREEN_WIDTH - 8) { scale = 1; box_width = text_width("NixelOS", scale) + 32; box_height = 16 * scale + 32; }
    if (box_height > SCREEN_HEIGHT - 8) { box_height = SCREEN_HEIGHT - 8; }
    uint32_t elapsed_ms = (uint32_t)(now_ns / NS_PER_MS);
    int span_x = SCREEN_WIDTH - box_width;
    int span_y = SCREEN_HEIGHT - box_height;
    int32_t x = triangle((uint32_t)(((uint64_t)elapsed_ms * 110u) / 1000u), span_x);
    int32_t y = triangle((uint32_t)(((uint64_t)elapsed_ms * 73u) / 1000u), span_y);
    uint32_t color = colors[(now_ns / NS_PER_SEC) % (sizeof(colors) / sizeof(colors[0]))];

    display_fill_rect(x + 6, y + 6, box_width, box_height, 0x00070A12);
    display_fill_rect(x, y, box_width, box_height, 0x00101828);
    display_fill_rect(x, y, box_width, 2, color);
    display_fill_rect(x, y + box_height - 2, box_width, 2, color);
    display_fill_rect(x, y, 2, box_height, color);
    display_fill_rect(x + box_width - 2, y, 2, box_height, color);

    int32_t text_x = x + (box_width - text_width("NixelOS", scale)) / 2;
    int32_t text_y = y + (box_height - 16 * scale) / 2;
    scaled_text("NixelOS", text_x, text_y, scale, color);
}

static void draw_stars(void) {
    int32_t center_x = SCREEN_WIDTH / 2, center_y = SCREEN_HEIGHT / 2;
    for (int i = 0; i < STAR_COUNT; i++) {
        int z = star_z[i];
        if (z <= 0) continue;
        int32_t x = center_x + ((int32_t)star_x[i] * 256) / z;
        int32_t y = center_y + ((int32_t)star_y[i] * 256) / z;
        if (x < 0 || x >= SCREEN_WIDTH || y < 0 || y >= SCREEN_HEIGHT) continue;
        uint32_t brightness = (uint32_t)(255 - (z * 255) / 2048);
        if (brightness < 48) brightness = 48;
        uint32_t color = ((brightness * 3 / 4) << 16) |
                         ((brightness * 3 / 4) << 8) | brightness;
        int size = z < 320 ? 3 : z < 768 ? 2 : 1;
        display_fill_rect(x, y, size, size, color);
    }
}

static int32_t pipe_sin(uint16_t angle) {
    uint16_t index = (uint16_t)(angle >> 10) & 63u;
    uint16_t fraction = angle & 1023u;
    int32_t a = pipe_sine[index];
    int32_t b = pipe_sine[(index + 1) & 63u];
    return a + (((b - a) * (int32_t)fraction) >> 10);
}

static int32_t pipe_cos(uint16_t angle) {
    return pipe_sin((uint16_t)(angle + 16384u));
}

static int pipe_isqrt(int value) {
    if (value <= 0) return 0;
    int x = value, y = (x + 1) / 2;
    while (y < x) { x = y; y = (x + value / x) / 2; }
    return x;
}

static void pipe_fill_span(int32_t y, int32_t x0, int32_t x1, uint32_t color) {
    if (!pipe_buffer || y < 0 || y >= SCREEN_HEIGHT) return;
    if (x0 > x1) { int32_t swap = x0; x0 = x1; x1 = swap; }
    if (x1 < 0 || x0 >= SCREEN_WIDTH) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= SCREEN_WIDTH) x1 = SCREEN_WIDTH - 1;
    uint32_t* row = pipe_buffer + y * SCREEN_WIDTH;
    for (int32_t x = x0; x <= x1; x++) row[x] = color;
}

static void pipe_fill_column(int32_t x, int32_t y0, int32_t y1, uint32_t color) {
    if (!pipe_buffer || x < 0 || x >= SCREEN_WIDTH) return;
    if (y0 > y1) { int32_t swap = y0; y0 = y1; y1 = swap; }
    if (y1 < 0 || y0 >= SCREEN_HEIGHT) return;
    if (y0 < 0) y0 = 0;
    if (y1 >= SCREEN_HEIGHT) y1 = SCREEN_HEIGHT - 1;
    for (int32_t y = y0; y <= y1; y++) pipe_buffer[y * SCREEN_WIDTH + x] = color;
}

static void pipe_fill_circle(int32_t cx, int32_t cy, int32_t radius, uint32_t color) {
    if (radius <= 0) return;
    for (int32_t dy = -radius; dy <= radius; dy++) {
        int32_t width = pipe_isqrt(radius * radius - dy * dy);
        pipe_fill_span(cy + dy, cx - width, cx + width, color);
    }
}

static void pipe_tube(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                      int32_t r0, int32_t r1, uint32_t color) {
    int32_t dx = x1 - x0, dy = y1 - y0;
    int32_t adx = dx < 0 ? -dx : dx;
    int32_t ady = dy < 0 ? -dy : dy;
    int32_t steps = adx > ady ? adx : ady;
    if (steps <= 0) {
        pipe_fill_circle(x0, y0, r0, color);
        return;
    }
    for (int32_t i = 0; i <= steps; i++) {
        int32_t x = x0 + dx * i / steps;
        int32_t y = y0 + dy * i / steps;
        int32_t r = r0 + (r1 - r0) * i / steps;
        if (r < 1) r = 1;
        if (adx >= ady) pipe_fill_column(x, y - r, y + r, color);
        else pipe_fill_span(y, x - r, x + r, color);
    }
}

static void pipe_project(int32_t x, int32_t y, int32_t z,
                         int32_t sin_a, int32_t cos_a,
                         int32_t* screen_x, int32_t* screen_y, int32_t* depth) {
    int32_t rz = (z * cos_a - x * sin_a) >> 15;
    int32_t rx = (x * cos_a + z * sin_a) >> 15;
    int32_t ty = (y * PIPE_TILT_COS - rz * PIPE_TILT_SIN) >> 15;
    int32_t tz = (rz * PIPE_TILT_COS + y * PIPE_TILT_SIN) >> 15;
    int32_t zc = PIPE_CAMERA + tz;
    if (zc < 2000) zc = 2000;
    int32_t focal = SCREEN_HEIGHT;
    *screen_x = SCREEN_WIDTH / 2 + (rx * focal) / zc;
    *screen_y = SCREEN_HEIGHT / 2 + (ty * focal) / zc;
    *depth = zc;
}

static uint32_t pipe_color(uint32_t base, int depth, uint8_t axis, int level) {
    int t = (14000 - depth) * 100 / 8000;
    if (t < 0) t = 0;
    if (t > 100) t = 100;
    int strength = 42 + t * 58 / 100;
    int family = axis >> 1;
    if (family == 1) strength = strength * 88 / 100;
    else if (family == 2) strength = strength * 78 / 100;
    int factor = level == 0 ? 45 : level == 1 ? 100 : 145;
    strength = strength * factor / 100;
    int r = (int)((base >> 16) & 0xFF) * strength / 100;
    int g = (int)((base >> 8) & 0xFF) * strength / 100;
    int b = (int)(base & 0xFF) * strength / 100;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

typedef struct {
    int32_t x0, y0, x1, y1;
    int32_t r0, r1;
    int32_t depth;
    uint32_t color;
    uint8_t axis;
    uint8_t cap0, cap1;
} pipe_projected_t;

static void draw_pipes(uint64_t now_ns) {
    pipe_buffer = display_get_backbuffer();
    if (!pipe_buffer) return;

    uint16_t angle = (uint16_t)(now_ns / 2000000ull);
    int32_t sin_a = pipe_sin(angle), cos_a = pipe_cos(angle);
    static pipe_projected_t items[PIPE_SNAKES * PIPE_SEGMENTS];
    int count = 0;

    for (int s = 0; s < PIPE_SNAKES; s++) {
        pipe_snake_t* snake = &pipe_snakes[s];
        int start = (snake->head - snake->count + PIPE_SEGMENTS) % PIPE_SEGMENTS;
        for (int k = 0; k < snake->count; k++) {
            int index = (start + k) % PIPE_SEGMENTS;
            pipe_segment_t* segment = &snake->segments[index];
            pipe_projected_t* item = &items[count];
            int32_t depth0, depth1;
            pipe_project(segment->x0, segment->y0, segment->z0, sin_a, cos_a,
                         &item->x0, &item->y0, &depth0);
            pipe_project(segment->x1, segment->y1, segment->z1, sin_a, cos_a,
                         &item->x1, &item->y1, &depth1);
            item->r0 = (SCREEN_HEIGHT * PIPE_RADIUS) / depth0;
            item->r1 = (SCREEN_HEIGHT * PIPE_RADIUS) / depth1;
            if (item->r0 < 2) item->r0 = 2;
            if (item->r1 < 2) item->r1 = 2;
            if (item->r0 > 58) item->r0 = 58;
            if (item->r1 > 58) item->r1 = 58;
            item->depth = (depth0 + depth1) / 2;
            item->color = snake->color;
            item->axis = segment->axis;
            uint8_t previous = k ? snake->segments[(index + PIPE_SEGMENTS - 1) % PIPE_SEGMENTS].axis : 0xFF;
            uint8_t next = k + 1 < snake->count ? snake->segments[(index + 1) % PIPE_SEGMENTS].axis : 0xFF;
            item->cap0 = k == 0 || previous != segment->axis;
            item->cap1 = k + 1 == snake->count || next != segment->axis;
            count++;
        }
    }

    /* Painter's algorithm: farthest segments first. */
    for (int i = 1; i < count; i++) {
        pipe_projected_t key = items[i];
        int j = i - 1;
        while (j >= 0 && items[j].depth < key.depth) {
            items[j + 1] = items[j];
            j--;
        }
        items[j + 1] = key;
    }

    for (int i = 0; i < count; i++) {
        pipe_projected_t* item = &items[i];
        uint32_t edge = pipe_color(item->color, item->depth, item->axis, 0);
        uint32_t body = pipe_color(item->color, item->depth, item->axis, 1);
        uint32_t shine = pipe_color(item->color, item->depth, item->axis, 2);

        pipe_tube(item->x0, item->y0, item->x1, item->y1,
                  item->r0, item->r1, edge);
        if (item->r0 > 3 && item->r1 > 3)
            pipe_tube(item->x0, item->y0, item->x1, item->y1,
                      item->r0 - 2, item->r1 - 2, body);
        if (item->cap0) {
            pipe_fill_circle(item->x0, item->y0, item->r0, edge);
            if (item->r0 > 3)
                pipe_fill_circle(item->x0, item->y0, item->r0 - 2, body);
        }
        if (item->cap1) {
            pipe_fill_circle(item->x1, item->y1, item->r1, edge);
            if (item->r1 > 3)
                pipe_fill_circle(item->x1, item->y1, item->r1 - 2, body);
        }
        if (item->r0 > 5 && item->r1 > 5) {
            int32_t offset0 = -item->r0 / 3, offset1 = -item->r1 / 3;
            pipe_tube(item->x0 + offset0, item->y0 + offset0,
                      item->x1 + offset1, item->y1 + offset1,
                      item->r0 / 3 + 1, item->r1 / 3 + 1, shine);
        }
    }

    pipe_buffer = 0;
}

static void draw_clock(void) {
    rtc_time_t time;
    rtc_get_time(&time);
    char clock[9];
    clock[0] = (char)('0' + time.hour / 10);
    clock[1] = (char)('0' + time.hour % 10);
    clock[2] = ':';
    clock[3] = (char)('0' + time.minute / 10);
    clock[4] = (char)('0' + time.minute % 10);
    clock[5] = ':';
    clock[6] = (char)('0' + time.second / 10);
    clock[7] = (char)('0' + time.second % 10);
    clock[8] = 0;

    char date[11];
    date[0] = (char)('0' + time.year / 1000);
    date[1] = (char)('0' + (time.year / 100) % 10);
    date[2] = (char)('0' + (time.year / 10) % 10);
    date[3] = (char)('0' + time.year % 10);
    date[4] = '-';
    date[5] = (char)('0' + time.month / 10);
    date[6] = (char)('0' + time.month % 10);
    date[7] = '-';
    date[8] = (char)('0' + time.day / 10);
    date[9] = (char)('0' + time.day % 10);
    date[10] = 0;

    int scale = SCREEN_WIDTH >= 640 ? 3 : 2;
    if (text_width(clock, scale) > SCREEN_WIDTH - 16) scale = 2;
    int32_t clock_y = SCREEN_HEIGHT / 2 - 20 * scale;
    centered_text(clock, clock_y, scale, 0x00CAD3F5);
    centered_text(date, clock_y + 20 * scale + 12, 1, 0x008087A2);
    centered_text("NixelOS", SCREEN_HEIGHT - 40, 1, 0x008AADF4);
}

static void animate(uint64_t now_ns) {
    if (now_ns - anim_last_ns < ANIM_STEP_NS) return;
    anim_last_ns = now_ns;
    if (style == STYLE_PIPES) {
        for (int i = 0; i < PIPE_SNAKES; i++) {
            pipe_snake_t* snake = &pipe_snakes[i];
            if (now_ns < snake->growth_ns) continue;
            pipe_add_segment(snake);
            snake->growth_ns = now_ns + PIPE_GROW_NS +
                (uint64_t)(random_u32() % 80u) * NS_PER_MS;
        }
        return;
    }
    if (style != STYLE_STARS) return;
    for (int i = 0; i < STAR_COUNT; i++) {
        int speed = 8 + (i % 4) * 5;
        star_z[i] -= (int16_t)speed;
        if (star_z[i] <= 24) {
            star_x[i] = (int16_t)((int)(random_u32() % 4096u) - 2048);
            star_y[i] = (int16_t)((int)(random_u32() % 4096u) - 2048);
            star_z[i] = (int16_t)(1024 + (int)(random_u32() % 1024u));
        }
    }
}

void screensaver_poll(uint64_t now_ns) {
    if (!active) {
        if (timeout_seconds > 0 &&
            now_ns - last_activity_ns >= (uint64_t)timeout_seconds * NS_PER_SEC)
            screensaver_activate();
        return;
    }
    animate(now_ns);
}

void screensaver_draw(void) {
    if (style == STYLE_PIPES) {
        display_fill_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0x00000000);
        draw_pipes(scheduler_clock());
        draw_hint();
        return;
    }
    draw_background();
    if (style == STYLE_STARS) {
        draw_stars();
        draw_hint();
    } else if (style == STYLE_CLOCK) {
        draw_clock();
    } else {
        draw_bounce(scheduler_clock());
        draw_hint();
    }
}
