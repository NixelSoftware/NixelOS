#include "keyboard.h"
#include "drivers/ps2.h"
#include "drivers/display/font.h"
#include "fs.h"

static uint8_t shift_held = 0;
static uint8_t caps_lock = 0;
static uint8_t control_held;
static uint8_t extended_scancode;

static const char unshifted_map[128] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0,   
    'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    0,   
    '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',
    0,   
    '*',
    0,   
    ' ', 
    0,   
};

static const char shifted_map[128] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0,   
    'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0,   
    '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?',
    0,   
    '*',
    0,   
    ' ', 
    0,   
};


static uint32_t layout_base[128], layout_shift[128], layout_altgr[128];
static uint8_t altgr_held, dead_mark, layouts_ready;

static uint32_t upper_cp(uint32_t c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 32;
    if (c == 0xFF) return 0x178;
    if (c == 0x3C2) return 0x3A3;                       /* final sigma */
    if (c >= 0x3B1 && c <= 0x3C9) return c - 32;        /* Greek */
    if (c >= 0x430 && c <= 0x44F) return c - 32;        /* Cyrillic */
    if (c >= 0x450 && c <= 0x45F) return c - 80;
    if (c == 0x491) return 0x490;
    return c;
}

static uint32_t dead_character(uint8_t mark) {
    switch (mark) {
        case FONT_ACCENT_ACUTE: return 0x00B4;
        case FONT_ACCENT_GRAVE: return 0x0060;
        case FONT_ACCENT_CIRCUMFLEX: return 0x005E;
        case FONT_ACCENT_TILDE: return 0x007E;
        case FONT_ACCENT_DIAERESIS: return 0x00A8;
        case FONT_ACCENT_CEDILLA: return 0x00B8;
        case FONT_ACCENT_RING: return 0x02DA;
        default: return 0;
    }
}

static void reset_us_layout(void) {
    for (int i = 0; i < 128; i++) {
        layout_base[i] = (uint8_t)unshifted_map[i];
        layout_shift[i] = (uint8_t)shifted_map[i];
        layout_altgr[i] = 0;
    }
    altgr_held = 0;
    dead_mark = 0;
    layouts_ready = 1;
}

static uint32_t read_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int keyboard_load_file(const char* path) {
    uint8_t data[1544];
    int size = fs_read_file(path, data, sizeof(data));
    if (size != (int)sizeof(data) || data[0] != 'N' || data[1] != 'X' ||
        data[2] != 'K' || data[3] != 'M' || data[4] != 1) return 0;
    const uint8_t* p = data + 8;
    for (int i = 0; i < 128; i++, p += 4) layout_base[i] = read_u32(p);
    for (int i = 0; i < 128; i++, p += 4) layout_shift[i] = read_u32(p);
    for (int i = 0; i < 128; i++, p += 4) layout_altgr[i] = read_u32(p);
    altgr_held = 0;
    dead_mark = 0;
    layouts_ready = 1;
    return 1;
}

int keyboard_load_layout(const char* name) {
    if (!name || !name[0]) return 0;
    static const char* directories[] = {
        "/usr/share/nixel/", "/usr/share/nixel/keymaps/", "/etc/keymaps/"
    };
    int extension = 0;
    int length = 0;
    while (name[length]) {
        char c = name[length];
        if (c == '/' || c == '\\') return 0;
        length++;
    }
    if (length >= 5 && name[length-5] == '.' && name[length-4] == 'k' &&
        name[length-3] == 'm' && name[length-2] == 'a' && name[length-1] == 'p')
        extension = 1;
    for (unsigned d = 0; d < sizeof(directories) / sizeof(directories[0]); d++) {
        char path[FS_MAX_PATH];
        int n = 0;
        while (directories[d][n]) { path[n] = directories[d][n]; n++; }
        for (int i = 0; i < length && n < FS_MAX_PATH - 6; i++) path[n++] = name[i];
        if (!extension) {
            path[n++] = '.'; path[n++] = 'k'; path[n++] = 'm'; path[n++] = 'a'; path[n++] = 'p';
        }
        path[n] = 0;
        if (keyboard_load_file(path)) return 1;
    }
    return 0;
}

void keyboard_load_system(void) {
    char name[32];
    int size = fs_read_file("/etc/keymap", (uint8_t*)name, sizeof(name) - 1);
    if (size > 0) {
        name[size] = 0;
        while (size > 0 && (name[size-1] == '\n' || name[size-1] == '\r' ||
                            name[size-1] == ' ' || name[size-1] == '\t'))
            name[--size] = 0;
        if (size && keyboard_load_layout(name)) return;
    }
    keyboard_load_layout("en-us");
}

static void ps2_kbd_wait_write(void) {
    for (volatile int i = 0; i < 10000; i++) {
        if (!(ps2_controller_status() & 0x02)) {
            return;
        }
    }
}


static void ps2_kbd_wait_read(void) {
    for (volatile int i = 0; i < 10000; i++) {
        if (ps2_controller_status() & 0x01) {
            ps2_controller_read_data();
            return;
        }
    }
}


static void update_keyboard_leds(void) {
    ps2_kbd_wait_write();
    ps2_controller_write(0x60, 0xED);
    ps2_kbd_wait_read();       

    uint8_t led_status = 0;
    if (caps_lock) {
        led_status |= 0x04;    
    }

    ps2_kbd_wait_write();
    ps2_controller_write(0x60, led_status);
    ps2_kbd_wait_read();       
}

uint8_t kbd_get_caps_lock(void) {
    return caps_lock;
}

uint8_t kbd_shift_held(void) {
    return shift_held;
}

uint8_t kbd_modifiers(void) {
    return (uint8_t)((shift_held ? 1u : 0u) | (control_held ? 2u : 0u));
}

uint32_t kbd_scancode_to_ascii(uint8_t scancode) {
    if (!layouts_ready) reset_us_layout();
    if (scancode == 0xE0) {
        extended_scancode = 1;
        return 0;
    }
    uint8_t extended = extended_scancode;
    extended_scancode = 0;
    if (extended && (scancode & 0x7F) == 0x38) {
        altgr_held = (scancode & 0x80) ? 0 : 1;
        return 0;
    }
    if ((scancode & 0x7F) == 0x1D) {
        uint8_t mask = extended ? 2u : 1u;
        if (scancode & 0x80) control_held &= (uint8_t)~mask;
        else control_held |= mask;
        return 0;
    }
    if (control_held && scancode == 0x2E) return 3;
    if (control_held && scancode == 0x2F) return 22;
    if (control_held && scancode == 0x2D) return 24;
    if (scancode == 0x2A || scancode == 0x36) {
        shift_held = 1;
        return 0;
    }
    if (scancode == (0x2A | 0x80) || scancode == (0x36 | 0x80)) {
        shift_held = 0;
        return 0;
    }
    if (scancode == 0x3A) {
        caps_lock = !caps_lock;
        update_keyboard_leds();
        return 0;
    }
    if (scancode & 0x80) return 0;
    if (scancode >= 128) return 0;

    uint32_t base = layout_base[scancode];
    uint32_t shifted = layout_shift[scancode];
    if (caps_lock && shifted && shifted == upper_cp(base)) {
        uint32_t swap = base; base = shifted; shifted = swap;
    }
    /* AltGr normally selects layout_altgr; with Shift held, letters on that
     * layer (the Latin letters of non-Latin layouts) become capitals. */
    uint32_t value = altgr_held ? (layout_altgr[scancode] ? layout_altgr[scancode] : base)
                                : (shift_held ? shifted : base);
    if (altgr_held && shift_held && layout_altgr[scancode]) {
        value = upper_cp(layout_altgr[scancode]);
        if (caps_lock) value = layout_altgr[scancode];
    }
    if (value >= 0x110000) {
        dead_mark = (uint8_t)(value & 0xFF);
        return 0;
    }
    if (dead_mark && value) {
        uint8_t mark = dead_mark;
        dead_mark = 0;
        uint32_t composed = font_compose(value, mark);
        if (composed) return composed;
        if (value == ' ') return dead_character(mark);
    }
    return value;
}
