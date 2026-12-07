#include "../../system/user/sys_api.h"

#define TILE_SIZE 64u
#define MAX_UPDATE_RECTS 1024u
#define SEND_CHUNK 1400u
#define CAPTURE_INTERVAL 33u
#define DEFAULT_VNC_PORT 5900u

typedef struct {
    uint32_t x, y, width, height;
} screen_rect_t;

typedef struct {
    uint8_t bits_per_pixel;
    uint8_t depth;
    uint8_t big_endian;
    uint8_t true_color;
    uint16_t red_max;
    uint16_t green_max;
    uint16_t blue_max;
    uint8_t red_shift;
    uint8_t green_shift;
    uint8_t blue_shift;
    uint8_t fast_rgb;
} pixel_format_t;

static pixel_format_t format;
static uint32_t screen_width;
static uint32_t screen_height;
static uint32_t screen_bytes;
static uint32_t tiles_x;
static uint32_t tiles_y;
static uint32_t* current_pixels;
static uint32_t* previous_pixels;
static uint8_t* dirty_tiles;
static uint8_t* output_pixels;
static uint32_t output_capacity;
static screen_rect_t update_rects[MAX_UPDATE_RECTS];
static uint32_t update_rect_count;
static int32_t client_fd = -1;
static int pending_update;
static int pending_incremental;
static int force_full;
static screen_rect_t pending_rect;
static uint32_t last_capture_tick;
static uint8_t shift_held;

static const uint8_t letter_scancodes[26] = {
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22,
    0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
    0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14,
    0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C
};

static uint32_t text_length(const char* text) {
    uint32_t length = 0;
    while (text[length]) length++;
    return length;
}

static void print(const char* text) {
    (void)sys_write(text, text_length(text));
}

static void print_u32(uint32_t value) {
    char digits[11];
    int count = 0;
    if (!value) {
        print("0");
        return;
    }
    while (value) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    char output[11];
    int length = 0;
    while (count) output[length++] = digits[--count];
    output[length] = '\0';
    print(output);
}

static uint32_t min_u32(uint32_t left, uint32_t right) {
    return left < right ? left : right;
}

static uint32_t max_u32(uint32_t left, uint32_t right) {
    return left > right ? left : right;
}

static uint16_t read_be16(const uint8_t* data) {
    return (uint16_t)(((uint16_t)data[0] << 8) | data[1]);
}

static uint32_t read_be32(const uint8_t* data) {
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | (uint32_t)data[3];
}

static void write_be16(uint8_t* data, uint16_t value) {
    data[0] = (uint8_t)(value >> 8);
    data[1] = (uint8_t)value;
}

static void write_be32(uint8_t* data, uint32_t value) {
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

static void set_default_format(void) {
    format.bits_per_pixel = 32;
    format.depth = 24;
    format.big_endian = 0;
    format.true_color = 1;
    format.red_max = 255;
    format.green_max = 255;
    format.blue_max = 255;
    format.red_shift = 16;
    format.green_shift = 8;
    format.blue_shift = 0;
    format.fast_rgb = 1;
}

static void update_fast_rgb(void) {
    format.fast_rgb = (format.bits_per_pixel == 32 && !format.big_endian &&
                       format.true_color && format.red_max == 255 &&
                       format.green_max == 255 && format.blue_max == 255 &&
                       format.red_shift == 16 && format.green_shift == 8 &&
                       format.blue_shift == 0);
}

static int allocate_buffers(void) {
    user_screen_info_t info;
    if (sys_screen_info(&info) != 0 || !info.width || !info.height)
        return 0;
    screen_width = info.width;
    screen_height = info.height;
    screen_bytes = screen_width * screen_height * 4u;
    tiles_x = (screen_width + TILE_SIZE - 1u) / TILE_SIZE;
    tiles_y = (screen_height + TILE_SIZE - 1u) / TILE_SIZE;
    current_pixels = (uint32_t*)sys_memory_alloc(screen_bytes);
    previous_pixels = (uint32_t*)sys_memory_alloc(screen_bytes);
    dirty_tiles = (uint8_t*)sys_memory_alloc(tiles_x * tiles_y);
    output_capacity = screen_width * TILE_SIZE * 4u;
    output_pixels = (uint8_t*)sys_memory_alloc(output_capacity);
    if (!current_pixels || !previous_pixels || !dirty_tiles || !output_pixels)
        return 0;
    return 1;
}

static int read_exact(void* destination, uint32_t length) {
    uint8_t* output = (uint8_t*)destination;
    while (length) {
        uint32_t chunk = length > 4096u ? 4096u : length;
        int32_t count = sys_tcp_read((uint32_t)client_fd, output, chunk);
        if (count > 0) {
            output += count;
            length -= (uint32_t)count;
            continue;
        }
        if (count < 0) return 0;
        int32_t state = sys_tcp_state((uint32_t)client_fd);
        if (state == USER_TCP_CLOSED || state == USER_TCP_CLOSE_WAIT)
            return 0;
        sys_yield();
    }
    return 1;
}

static int send_all(const void* source, uint32_t length) {
    const uint8_t* data = (const uint8_t*)source;
    while (length) {
        uint32_t chunk = length > SEND_CHUNK ? SEND_CHUNK : length;
        int32_t result = sys_tcp_send((uint32_t)client_fd, data, chunk);
        if (result > 0) {
            data += chunk;
            length -= chunk;
            continue;
        }
        int32_t state = sys_tcp_state((uint32_t)client_fd);
        if (state == USER_TCP_CLOSED || state == USER_TCP_CLOSE_WAIT)
            return 0;
        sys_yield();
    }
    return 1;
}

static int capture_screen(void) {
    user_screen_rect_t rect;
    rect.x = 0;
    rect.y = 0;
    rect.width = screen_width;
    rect.height = screen_height;
    int32_t result = sys_screen_read(&rect, current_pixels, screen_bytes);
    if (result != (int32_t)screen_bytes) return 0;

    for (uint32_t tile_y = 0; tile_y < tiles_y; tile_y++) {
        uint32_t y0 = tile_y * TILE_SIZE;
        uint32_t height = min_u32(TILE_SIZE, screen_height - y0);
        for (uint32_t tile_x = 0; tile_x < tiles_x; tile_x++) {
            uint32_t x0 = tile_x * TILE_SIZE;
            uint32_t width = min_u32(TILE_SIZE, screen_width - x0);
            uint8_t changed = 0;
            uint32_t* current_row = current_pixels + y0 * screen_width + x0;
            uint32_t* previous_row = previous_pixels + y0 * screen_width + x0;
            for (uint32_t row = 0; row < height; row++) {
                for (uint32_t col = 0; col < width; col++) {
                    uint32_t pixel = current_row[col];
                    if (pixel != previous_row[col]) changed = 1;
                    previous_row[col] = pixel;
                }
                current_row += screen_width;
                previous_row += screen_width;
            }
            if (changed) dirty_tiles[tile_y * tiles_x + tile_x] = 1;
        }
    }
    return 1;
}

static int tile_should_send(uint32_t tile_x, uint32_t tile_y, int incremental) {
    if (!incremental) return 1;
    return dirty_tiles[tile_y * tiles_x + tile_x] != 0;
}

static uint32_t build_update_rects(const screen_rect_t* request, int incremental) {
    update_rect_count = 0;
    uint32_t left = request->x;
    uint32_t top = request->y;
    uint32_t right = request->x + request->width;
    uint32_t bottom = request->y + request->height;
    if (right > screen_width) right = screen_width;
    if (bottom > screen_height) bottom = screen_height;
    if (left >= right || top >= bottom) return 0;

    uint32_t first_tx = left / TILE_SIZE;
    uint32_t last_tx = (right - 1u) / TILE_SIZE;
    uint32_t first_ty = top / TILE_SIZE;
    uint32_t last_ty = (bottom - 1u) / TILE_SIZE;

    for (uint32_t tile_y = first_ty; tile_y <= last_ty; tile_y++) {
        uint32_t y0 = max_u32(tile_y * TILE_SIZE, top);
        uint32_t y1 = min_u32((tile_y + 1u) * TILE_SIZE, bottom);
        if (y0 >= y1) continue;
        uint32_t tile_x = first_tx;
        while (tile_x <= last_tx) {
            while (tile_x <= last_tx &&
                   !tile_should_send(tile_x, tile_y, incremental))
                tile_x++;
            if (tile_x > last_tx) break;
            uint32_t run_start = tile_x;
            while (tile_x <= last_tx &&
                   tile_should_send(tile_x, tile_y, incremental))
                tile_x++;
            uint32_t run_end = tile_x;
            uint32_t x0 = max_u32(run_start * TILE_SIZE, left);
            uint32_t x1 = min_u32(run_end * TILE_SIZE, right);
            if (x0 >= x1) continue;
            if (update_rect_count >= MAX_UPDATE_RECTS) return update_rect_count;
            update_rects[update_rect_count].x = x0;
            update_rects[update_rect_count].y = y0;
            update_rects[update_rect_count].width = x1 - x0;
            update_rects[update_rect_count].height = y1 - y0;
            update_rect_count++;
        }
    }
    return update_rect_count;
}

static void clear_sent_tiles(const screen_rect_t* request) {
    uint32_t left = request->x;
    uint32_t top = request->y;
    uint32_t right = request->x + request->width;
    uint32_t bottom = request->y + request->height;
    if (right > screen_width) right = screen_width;
    if (bottom > screen_height) bottom = screen_height;
    if (left >= right || top >= bottom) return;

    uint32_t first_tx = left / TILE_SIZE;
    uint32_t last_tx = (right - 1u) / TILE_SIZE;
    uint32_t first_ty = top / TILE_SIZE;
    uint32_t last_ty = (bottom - 1u) / TILE_SIZE;

    for (uint32_t tile_y = first_ty; tile_y <= last_ty; tile_y++) {
        uint32_t y0 = tile_y * TILE_SIZE;
        uint32_t y1 = min_u32((tile_y + 1u) * TILE_SIZE, screen_height);
        if (y0 < top || y1 > bottom) continue;
        for (uint32_t tile_x = first_tx; tile_x <= last_tx; tile_x++) {
            uint32_t x0 = tile_x * TILE_SIZE;
            uint32_t x1 = min_u32((tile_x + 1u) * TILE_SIZE, screen_width);
            if (x0 < left || x1 > right) continue;
            dirty_tiles[tile_y * tiles_x + tile_x] = 0;
        }
    }
}

static uint32_t convert_pixel(uint32_t pixel) {
    uint32_t red = (pixel >> 16) & 0xFFu;
    uint32_t green = (pixel >> 8) & 0xFFu;
    uint32_t blue = pixel & 0xFFu;
    uint32_t value = 0;
    if (format.red_max)
        value |= (red * (uint32_t)format.red_max / 255u) << format.red_shift;
    if (format.green_max)
        value |= (green * (uint32_t)format.green_max / 255u) << format.green_shift;
    if (format.blue_max)
        value |= (blue * (uint32_t)format.blue_max / 255u) << format.blue_shift;
    return value;
}

static int send_rect_pixels(const screen_rect_t* rect) {
    uint32_t bytes_per_pixel = format.bits_per_pixel / 8u;
    uint8_t* output = output_pixels;
    for (uint32_t row = 0; row < rect->height; row++) {
        const uint32_t* source =
            current_pixels + (rect->y + row) * screen_width + rect->x;
        if (format.fast_rgb) {
            for (uint32_t col = 0; col < rect->width; col++) {
                uint32_t value = source[col];
                output[0] = (uint8_t)value;
                output[1] = (uint8_t)(value >> 8);
                output[2] = (uint8_t)(value >> 16);
                output[3] = (uint8_t)(value >> 24);
                output += 4;
            }
        } else {
            for (uint32_t col = 0; col < rect->width; col++) {
                uint32_t value = convert_pixel(source[col]);
                if (bytes_per_pixel == 4) {
                    if (format.big_endian) {
                        output[0] = (uint8_t)(value >> 24);
                        output[1] = (uint8_t)(value >> 16);
                        output[2] = (uint8_t)(value >> 8);
                        output[3] = (uint8_t)value;
                    } else {
                        output[0] = (uint8_t)value;
                        output[1] = (uint8_t)(value >> 8);
                        output[2] = (uint8_t)(value >> 16);
                        output[3] = (uint8_t)(value >> 24);
                    }
                } else if (bytes_per_pixel == 2) {
                    if (format.big_endian) {
                        output[0] = (uint8_t)(value >> 8);
                        output[1] = (uint8_t)value;
                    } else {
                        output[0] = (uint8_t)value;
                        output[1] = (uint8_t)(value >> 8);
                    }
                } else {
                    output[0] = (uint8_t)value;
                }
                output += bytes_per_pixel;
            }
        }
    }
    uint32_t data_length = rect->width * rect->height * bytes_per_pixel;
    return send_all(output_pixels, data_length);
}

static int send_update(int incremental, const screen_rect_t* request) {
    uint32_t count = build_update_rects(request, incremental);
    if (!count) return 0;

    uint8_t header[4];
    header[0] = 0;
    header[1] = 0;
    write_be16(header + 2, (uint16_t)count);
    if (!send_all(header, sizeof(header))) return -1;

    for (uint32_t i = 0; i < count; i++) {
        uint8_t rect_header[12];
        write_be16(rect_header + 0, (uint16_t)update_rects[i].x);
        write_be16(rect_header + 2, (uint16_t)update_rects[i].y);
        write_be16(rect_header + 4, (uint16_t)update_rects[i].width);
        write_be16(rect_header + 6, (uint16_t)update_rects[i].height);
        write_be32(rect_header + 8, 0);
        if (!send_all(rect_header, sizeof(rect_header))) return -1;
        if (!send_rect_pixels(&update_rects[i])) return -1;
    }

    clear_sent_tiles(request);
    return 1;
}

static int process_pending(void) {
    if (!pending_update) return 1;
    uint32_t now = sys_get_ticks();
    if (last_capture_tick && now - last_capture_tick < CAPTURE_INTERVAL)
        return 1;
    last_capture_tick = now;
    if (!capture_screen()) return 0;

    int incremental = pending_incremental && !force_full;
    int sent = send_update(incremental, &pending_rect);
    if (sent < 0) return 0;
    if (sent) {
        pending_update = 0;
        force_full = 0;
    } else if (!incremental) {
        pending_update = 0;
        force_full = 0;
    }
    return 1;
}

static int perform_handshake(void) {
    static const char server_version[] = "RFB 003.008\n";
    if (!send_all(server_version, 12)) return 0;

    uint8_t version[12];
    if (!read_exact(version, sizeof(version))) return 0;

    int major = 0;
    int minor = 0;
    for (uint32_t i = 4; i < 7; i++) {
        if (version[i] < '0' || version[i] > '9') return 0;
        major = major * 10 + (version[i] - '0');
    }
    for (uint32_t i = 8; i < 11; i++) {
        if (version[i] < '0' || version[i] > '9') return 0;
        minor = minor * 10 + (version[i] - '0');
    }
    if (major != 3) return 0;

    int protocol = minor >= 8 ? 8 : (minor == 7 ? 7 : 3);
    if (protocol == 3) {
        uint8_t security[4] = {0, 0, 0, 1};
        if (!send_all(security, sizeof(security))) return 0;
    } else {
        uint8_t security_types[2] = {1, 1};
        if (!send_all(security_types, sizeof(security_types))) return 0;
        uint8_t chosen = 0;
        if (!read_exact(&chosen, 1) || chosen != 1) return 0;
        if (protocol >= 8) {
            uint8_t result[4] = {0, 0, 0, 0};
            if (!send_all(result, sizeof(result))) return 0;
        }
    }

    uint8_t client_init = 0;
    if (!read_exact(&client_init, 1)) return 0;

    uint8_t init[24];
    write_be16(init + 0, (uint16_t)screen_width);
    write_be16(init + 2, (uint16_t)screen_height);
    init[4] = 32;
    init[5] = 24;
    init[6] = 0;
    init[7] = 1;
    write_be16(init + 8, 255);
    write_be16(init + 10, 255);
    write_be16(init + 12, 255);
    init[14] = 16;
    init[15] = 8;
    init[16] = 0;
    init[17] = 0;
    init[18] = 0;
    init[19] = 0;

    static const char name[] = "NixelOS";
    write_be32(init + 20, (uint32_t)(sizeof(name) - 1));
    if (!send_all(init, sizeof(init))) return 0;
    if (!send_all(name, sizeof(name) - 1)) return 0;
    return 1;
}

static void inject_scancode(uint8_t scancode) {
    user_input_event_t event = {0};
    event.type = USER_INPUT_KEY;
    event.scancode = scancode;
    (void)sys_input_inject(&event);
}

static void inject_key(uint8_t scancode, int extended, int down) {
    if (extended) inject_scancode(0xE0);
    inject_scancode(down ? scancode : (uint8_t)(scancode | 0x80u));
}

static int map_keysym(uint32_t keysym, uint8_t* scancode,
                      uint8_t* extended, uint8_t* shift) {
    *extended = 0;
    *shift = 0;

    if (keysym >= 'a' && keysym <= 'z') {
        *scancode = letter_scancodes[keysym - 'a'];
        return 1;
    }
    if (keysym >= 'A' && keysym <= 'Z') {
        *scancode = letter_scancodes[keysym - 'A'];
        *shift = 1;
        return 1;
    }
    if (keysym >= '1' && keysym <= '9') {
        *scancode = (uint8_t)(0x02u + (keysym - '1'));
        return 1;
    }
    if (keysym == '0') {
        *scancode = 0x0B;
        return 1;
    }
    if (keysym == ' ') {
        *scancode = 0x39;
        return 1;
    }
    if (keysym >= 0xFFBE && keysym <= 0xFFC9) {
        uint32_t index = keysym - 0xFFBE;
        if (index < 10) *scancode = (uint8_t)(0x3B + index);
        else if (index == 10) *scancode = 0x57;
        else *scancode = 0x58;
        return 1;
    }
    if (keysym >= 0xFFB0 && keysym <= 0xFFB9) {
        static const uint8_t keypad[10] = {
            0x52, 0x4F, 0x50, 0x51, 0x4B,
            0x4C, 0x4D, 0x47, 0x48, 0x49
        };
        *scancode = keypad[keysym - 0xFFB0];
        return 1;
    }

    switch (keysym) {
        case '-': *scancode = 0x0C; return 1;
        case '=': *scancode = 0x0D; return 1;
        case '[': *scancode = 0x1A; return 1;
        case ']': *scancode = 0x1B; return 1;
        case ';': *scancode = 0x27; return 1;
        case '\'': *scancode = 0x28; return 1;
        case '`': *scancode = 0x29; return 1;
        case '\\': *scancode = 0x2B; return 1;
        case ',': *scancode = 0x33; return 1;
        case '.': *scancode = 0x34; return 1;
        case '/': *scancode = 0x35; return 1;
        case '!': *scancode = 0x02; *shift = 1; return 1;
        case '@': *scancode = 0x03; *shift = 1; return 1;
        case '#': *scancode = 0x04; *shift = 1; return 1;
        case '$': *scancode = 0x05; *shift = 1; return 1;
        case '%': *scancode = 0x06; *shift = 1; return 1;
        case '^': *scancode = 0x07; *shift = 1; return 1;
        case '&': *scancode = 0x08; *shift = 1; return 1;
        case '*': *scancode = 0x09; *shift = 1; return 1;
        case '(': *scancode = 0x0A; *shift = 1; return 1;
        case ')': *scancode = 0x0B; *shift = 1; return 1;
        case '_': *scancode = 0x0C; *shift = 1; return 1;
        case '+': *scancode = 0x0D; *shift = 1; return 1;
        case '{': *scancode = 0x1A; *shift = 1; return 1;
        case '}': *scancode = 0x1B; *shift = 1; return 1;
        case ':': *scancode = 0x27; *shift = 1; return 1;
        case '"': *scancode = 0x28; *shift = 1; return 1;
        case '~': *scancode = 0x29; *shift = 1; return 1;
        case '|': *scancode = 0x2B; *shift = 1; return 1;
        case '<': *scancode = 0x33; *shift = 1; return 1;
        case '>': *scancode = 0x34; *shift = 1; return 1;
        case '?': *scancode = 0x35; *shift = 1; return 1;
        case 0xFF08: *scancode = 0x0E; return 1;
        case 0xFF09: *scancode = 0x0F; return 1;
        case 0xFF0D: *scancode = 0x1C; return 1;
        case 0xFF1B: *scancode = 0x01; return 1;
        case 0xFF50: *scancode = 0x47; *extended = 1; return 1;
        case 0xFF51: *scancode = 0x4B; *extended = 1; return 1;
        case 0xFF52: *scancode = 0x48; *extended = 1; return 1;
        case 0xFF53: *scancode = 0x4D; *extended = 1; return 1;
        case 0xFF54: *scancode = 0x50; *extended = 1; return 1;
        case 0xFF55: *scancode = 0x49; *extended = 1; return 1;
        case 0xFF56: *scancode = 0x51; *extended = 1; return 1;
        case 0xFF57: *scancode = 0x4F; *extended = 1; return 1;
        case 0xFF63: *scancode = 0x52; *extended = 1; return 1;
        case 0xFFFF: *scancode = 0x53; *extended = 1; return 1;
        case 0xFFE1: *scancode = 0x2A; return 1;
        case 0xFFE2: *scancode = 0x36; return 1;
        case 0xFFE3: *scancode = 0x1D; return 1;
        case 0xFFE4: *scancode = 0x1D; *extended = 1; return 1;
        case 0xFFE5: *scancode = 0x3A; return 1;
        case 0xFFE9: *scancode = 0x38; return 1;
        case 0xFFEA: *scancode = 0x38; *extended = 1; return 1;
        case 0xFFEB: *scancode = 0x5B; *extended = 1; return 1;
        case 0xFFEC: *scancode = 0x5C; *extended = 1; return 1;
        case 0xFF67: *scancode = 0x5D; *extended = 1; return 1;
        case 0xFF8D: *scancode = 0x1C; *extended = 1; return 1;
        case 0xFFAA: *scancode = 0x37; return 1;
        case 0xFFAB: *scancode = 0x4E; return 1;
        case 0xFFAD: *scancode = 0x4A; return 1;
        case 0xFFAE: *scancode = 0x53; return 1;
        case 0xFFAF: *scancode = 0x35; *extended = 1; return 1;
        case 0xFF7F: *scancode = 0x45; return 1;
        case 0xFF14: *scancode = 0x46; return 1;
        case 0xFF61: *scancode = 0x37; *extended = 1; return 1;
        default: return 0;
    }
}

static void handle_key(int down, uint32_t keysym) {
    if (keysym == 0xFFE1 || keysym == 0xFFE2) {
        shift_held = down ? 1 : 0;
        uint8_t code = keysym == 0xFFE1 ? 0x2A : 0x36;
        inject_key(code, 0, down);
        return;
    }

    uint8_t scancode = 0;
    uint8_t extended = 0;
    uint8_t shift_required = 0;
    if (!map_keysym(keysym, &scancode, &extended, &shift_required))
        return;

    if (down) {
        int wrap_shift = shift_required && !shift_held;
        if (wrap_shift) inject_scancode(0x2A);
        inject_key(scancode, extended, 1);
        if (wrap_shift) inject_scancode(0xAA);
    } else {
        inject_key(scancode, extended, 0);
    }
}

static void inject_pointer(uint8_t mask, uint32_t x, uint32_t y) {
    if (x >= screen_width) x = screen_width - 1u;
    if (y >= screen_height) y = screen_height - 1u;

    uint32_t buttons = 0;
    if (mask & 1u) buttons |= 1u;
    if (mask & 4u) buttons |= 2u;
    if (mask & 2u) buttons |= 4u;

    user_input_event_t event = {0};
    event.type = USER_INPUT_MOUSE_ABS;
    event.x = (int32_t)x;
    event.y = (int32_t)y;
    event.buttons = buttons;
    (void)sys_input_inject(&event);
}

static void apply_pixel_format(const uint8_t* data) {
    uint8_t bits_per_pixel = data[0];
    uint8_t depth = data[1];
    uint8_t big_endian = data[2];
    uint8_t true_color = data[3];
    uint16_t red_max = read_be16(data + 4);
    uint16_t green_max = read_be16(data + 6);
    uint16_t blue_max = read_be16(data + 8);
    uint8_t red_shift = data[10];
    uint8_t green_shift = data[11];
    uint8_t blue_shift = data[12];

    if (bits_per_pixel != 8 && bits_per_pixel != 16 && bits_per_pixel != 32)
        return;
    if (!true_color || !red_max || !green_max || !blue_max) return;
    if (red_shift >= bits_per_pixel || green_shift >= bits_per_pixel ||
        blue_shift >= bits_per_pixel)
        return;
    if ((uint32_t)red_max > (0xFFFFFFFFu >> red_shift) ||
        (uint32_t)green_max > (0xFFFFFFFFu >> green_shift) ||
        (uint32_t)blue_max > (0xFFFFFFFFu >> blue_shift))
        return;

    format.bits_per_pixel = bits_per_pixel;
    format.depth = depth;
    format.big_endian = big_endian ? 1 : 0;
    format.true_color = 1;
    format.red_max = red_max;
    format.green_max = green_max;
    format.blue_max = blue_max;
    format.red_shift = red_shift;
    format.green_shift = green_shift;
    format.blue_shift = blue_shift;
    update_fast_rgb();
    force_full = 1;
}

static int handle_message(uint8_t type) {
    switch (type) {
        case 0: {
            uint8_t data[19];
            if (!read_exact(data, sizeof(data))) return 0;
            apply_pixel_format(data + 3);
            return 1;
        }
        case 2: {
            uint8_t header[3];
            if (!read_exact(header, sizeof(header))) return 0;
            uint32_t remaining = (uint32_t)read_be16(header + 1) * 4u;
            uint8_t discard[128];
            while (remaining) {
                uint32_t chunk = remaining > sizeof(discard)
                               ? (uint32_t)sizeof(discard) : remaining;
                if (!read_exact(discard, chunk)) return 0;
                remaining -= chunk;
            }
            return 1;
        }
        case 3: {
            uint8_t data[9];
            if (!read_exact(data, sizeof(data))) return 0;
            pending_incremental = data[0] != 0;
            pending_rect.x = read_be16(data + 1);
            pending_rect.y = read_be16(data + 3);
            pending_rect.width = read_be16(data + 5);
            pending_rect.height = read_be16(data + 7);
            pending_update = 1;
            last_capture_tick = 0;
            return 1;
        }
        case 4: {
            uint8_t data[7];
            if (!read_exact(data, sizeof(data))) return 0;
            int down = data[0] != 0;
            uint32_t keysym = read_be32(data + 3);
            handle_key(down, keysym);
            return 1;
        }
        case 5: {
            uint8_t data[5];
            if (!read_exact(data, sizeof(data))) return 0;
            inject_pointer(data[0], read_be16(data + 1), read_be16(data + 3));
            return 1;
        }
        case 6: {
            uint8_t data[7];
            if (!read_exact(data, sizeof(data))) return 0;
            uint32_t remaining = read_be32(data + 3);
            if (remaining > 16u * 1024u * 1024u) return 0;
            uint8_t discard[128];
            while (remaining) {
                uint32_t chunk = remaining > sizeof(discard)
                               ? (uint32_t)sizeof(discard) : remaining;
                if (!read_exact(discard, chunk)) return 0;
                remaining -= chunk;
            }
            return 1;
        }
        default:
            return 0;
    }
}

static void reset_session(void) {
    set_default_format();
    shift_held = 0;
    pending_update = 0;
    pending_incremental = 0;
    force_full = 1;
    last_capture_tick = 0;
    uint32_t count = tiles_x * tiles_y;
    for (uint32_t i = 0; i < count; i++) dirty_tiles[i] = 0;
}

static void close_client(void) {
    if (client_fd >= 0) sys_tcp_close((uint32_t)client_fd);
    client_fd = -1;
    pending_update = 0;
    force_full = 1;
}

static uint16_t parse_port(const char* arguments) {
    if (!arguments) return DEFAULT_VNC_PORT;
    const char* text = arguments;
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return DEFAULT_VNC_PORT;
    if (text[0] == '-' && text[1] == 'p') {
        text += 2;
        while (*text == ' ' || *text == '\t' || *text == '=') text++;
    }
    uint32_t value = 0;
    while (*text >= '0' && *text <= '9') {
        value = value * 10u + (uint32_t)(*text - '0');
        if (value > 65535u) return 0;
        text++;
    }
    if (!value) return 0;
    return (uint16_t)value;
}

static int has_word(const char* arguments, const char* word) {
    const char* s = arguments;
    uint32_t length = 0;
    while (word[length]) length++;
    while (s && *s) {
        while (*s == ' ' || *s == '\t') s++;
        if (!*s) break;
        uint32_t i = 0;
        while (i < length && s[i] == word[i]) i++;
        if (i == length && (!s[i] || s[i] == ' ' || s[i] == '\t')) return 1;
        while (*s && *s != ' ' && *s != '\t') s++;
    }
    return 0;
}

static int install_service(void) {
    static const char unit[] =
        "description=VNC server\n"
        "exec=/usr/bin/vncserver.bin\n"
        "args=\n"
        "user=root\n"
        "restart=always\n"
        "enabled=1\n";
    (void)sys_fs_mkdir("/etc/services");
    if (sys_fs_write("/etc/services/vncserver.service", unit,
            sizeof(unit) - 1u) < 0)
        return -1;
    (void)sys_fs_chmod("/etc/services/vncserver.service", 0644);
    return 0;
}

void user_main(const char* arguments) {
    if (has_word(arguments, "--install")) {
        if (install_service() == 0) {
            print("vncserver: service installed at /etc/services/vncserver.service\n");
            print("vncserver: run 'svc reload' to load it, or reboot\n");
        } else {
            print("vncserver: service install failed (root required)\n");
        }
        return;
    }
    uint16_t port = parse_port(arguments);
    if (!port) {
        print("vncserver: invalid port\n");
        return;
    }
    if (!allocate_buffers()) {
        print("vncserver: cannot access screen or memory\n");
        return;
    }

    int32_t listener = sys_tcp_listen(port);
    if (listener < 0) {
        print(listener == SYS_ERR_PERMISSION
              ? "vncserver: permission denied; use a port above 1023 or run as root\n"
              : "vncserver: cannot bind port\n");
        return;
    }

    print("VNC server listening on port ");
    print_u32(port);
    print("\n");
    sys_detach();

    for (;;) {
        if (client_fd < 0) {
            int32_t accepted = sys_tcp_accept((uint32_t)listener);
            if (accepted <= 0) {
                sys_yield();
                continue;
            }
            client_fd = accepted;
            reset_session();
            if (!perform_handshake()) {
                close_client();
                continue;
            }
            continue;
        }

        if (!process_pending()) {
            close_client();
            continue;
        }

        uint8_t type = 0;
        int32_t count = sys_tcp_read((uint32_t)client_fd, &type, 1);
        if (count > 0) {
            if (!handle_message(type)) {
                close_client();
                continue;
            }
            continue;
        }
        if (count < 0) {
            close_client();
            continue;
        }

        int32_t state = sys_tcp_state((uint32_t)client_fd);
        if (state == USER_TCP_CLOSED || state == USER_TCP_CLOSE_WAIT) {
            close_client();
            continue;
        }
        sys_yield();
    }
}
