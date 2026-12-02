#include "../../system/graphics/wm/theme.h"
#include "../../kernel/types.h"
#include "../../kernel/fs.h"
#include "../../system/user/sys_api.h"

#define ROW_H 20
#define LIST_TOP 104
#define TOOLBAR_Y 28
#define STATUS_H 30
#define PROMPT_H 24
#define KEY_LEFT 0x4B
#define KEY_RIGHT 0x4D
#define KEY_UP 0x48
#define KEY_DOWN 0x50
#define KEY_HOME 0x47
#define KEY_END 0x4F
#define KEY_PAGE_UP 0x49
#define KEY_PAGE_DOWN 0x51
#define KEY_DELETE 0x53
#define KEY_REFRESH 0x3F
#define KEY_ESCAPE 0x01

typedef struct {
    char name[FS_MAX_FILENAME];
    uint8_t type;
    int size;
} entry_t;

static user_window_desc_t window;
static uint32_t window_handle;
static uint8_t close_requested;
static entry_t entries[FS_MAX_FILES];
static int entry_count;
static int selected_entry;
static int first_row;
static int sort_mode;
static int sort_descending;
static char current_dir[FS_MAX_PATH];
static char filter[16];
static char status_text[64];
static uint32_t picker_token;
static uint32_t open_token;
static int picker_finished;
static int prompt_mode;
static char prompt_text[FS_MAX_FILENAME];
static int prompt_length;
static int last_clicked = -1;
static uint32_t last_click_tick;

static void copy_text(char* out, const char* in, uint32_t capacity) {
    uint32_t i = 0;
    if (!capacity) return;
    while (in && in[i] && i + 1 < capacity) { out[i] = in[i]; i++; }
    out[i] = '\0';
}

static int name_compare(const char* a, const char* b) {
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 32);
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 32);
        if (ca != cb) return ca < cb ? -1 : 1;
        a++;
        b++;
    }
    if (*a) return 1;
    if (*b) return -1;
    return 0;
}

static int has_suffix(const char* path, const char* extension) {
    int length = 0, extension_length = 0;
    while (path[length]) length++;
    while (extension[extension_length]) extension_length++;
    if (length < extension_length) return 0;
    for (int i = 0; i < extension_length; i++) {
        char a = path[length - extension_length + i];
        char b = extension[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (b >= 'a' && b <= 'z') b = (char)(b - 32);
        if (a != b) return 0;
    }
    return 1;
}

static void join_path(const char* base, const char* name, char* out) {
    uint32_t n = 0;
    while (base[n] && n + 1 < FS_MAX_PATH) { out[n] = base[n]; n++; }
    if (n && out[n - 1] != '/' && n + 1 < FS_MAX_PATH) out[n++] = '/';
    uint32_t i = 0;
    while (name[i] && n + 1 < FS_MAX_PATH) out[n++] = name[i++];
    out[n] = '\0';
}

static void extension_label(const char* name, char* out, uint32_t capacity) {
    int length = 0, dot = -1;
    while (name[length]) {
        if (name[length] == '.') dot = length;
        length++;
    }
    if (dot < 0 || dot + 1 >= length) {
        copy_text(out, "File", capacity);
        return;
    }
    uint32_t i = 0;
    for (int j = dot + 1; name[j] && i + 1 < capacity; j++) {
        char c = name[j];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        out[i++] = c;
    }
    out[i] = '\0';
}

static void format_size(int bytes, char* out, uint32_t capacity) {
    char number[16];
    uint32_t n = 0;
    if (bytes < 0) {
        copy_text(out, "?", capacity);
        return;
    }
    if (bytes >= 1024 * 1024) {
        int whole = bytes / (1024 * 1024);
        int tenth = (bytes % (1024 * 1024)) * 10 / (1024 * 1024);
        if (whole >= 100) {
            int v = whole;
            char reverse[8];
            while (v) { reverse[n++] = (char)('0' + v % 10); v /= 10; }
            uint32_t i = 0;
            while (n) number[i++] = reverse[--n];
            number[i++] = ' ';
            number[i++] = 'M';
            number[i++] = 'B';
            number[i] = '\0';
        } else {
            int i = 0;
            if (whole >= 10) number[i++] = (char)('0' + whole / 10);
            number[i++] = (char)('0' + whole % 10);
            number[i++] = '.';
            number[i++] = (char)('0' + tenth);
            number[i++] = ' ';
            number[i++] = 'M';
            number[i++] = 'B';
            number[i] = '\0';
        }
    } else if (bytes >= 1024) {
        int whole = bytes / 1024;
        int i = 0;
        char reverse[8];
        while (whole) { reverse[n++] = (char)('0' + whole % 10); whole /= 10; }
        while (n) number[i++] = reverse[--n];
        number[i++] = ' ';
        number[i++] = 'K';
        number[i++] = 'B';
        number[i] = '\0';
    } else {
        int value = bytes;
        char reverse[8];
        if (!value) {
            copy_text(out, "0 B", capacity);
            return;
        }
        while (value) { reverse[n++] = (char)('0' + value % 10); value /= 10; }
        uint32_t i = 0;
        while (n) number[i++] = reverse[--n];
        number[i++] = ' ';
        number[i++] = 'B';
        number[i] = '\0';
    }
    copy_text(out, number, capacity);
}

static void set_status(const char* text_value) {
    copy_text(status_text, text_value ? text_value : "", sizeof(status_text));
}

static int is_directory(int index) {
    return index >= 0 && index < entry_count && (entries[index].type & FS_ATTR_DIRECTORY);
}

static int item_path(int index, char* out) {
    if (index < 0 || index >= entry_count) return 0;
    join_path(current_dir, entries[index].name, out);
    return 1;
}

static int selected_path(char* out) {
    return item_path(selected_entry, out);
}

static int draw_op(uint32_t operation, int32_t x, int32_t y, int32_t width,
                   int32_t height, const char* label, uint32_t color,
                   uint8_t pressed) {
    user_window_draw_t drawing = {0};
    drawing.operation = operation;
    drawing.x = x;
    drawing.y = y;
    drawing.width = width;
    drawing.height = height;
    drawing.text = label;
    drawing.color = color;
    drawing.pressed = pressed;
    return sys_window_draw(window_handle, &drawing);
}

static void fill(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color) {
    (void)draw_op(USER_WINDOW_DRAW_FILL, x, y, width, height, 0, color, 0);
}

static void label(int32_t x, int32_t y, const char* value, uint32_t color) {
    (void)draw_op(USER_WINDOW_DRAW_TEXT, x, y, 0, 0, value, color, 0);
}

static void button(int32_t x, int32_t y, int32_t width, int32_t height,
                   const char* value, uint8_t pressed) {
    (void)draw_op(USER_WINDOW_DRAW_BUTTON, x, y, width, height, value, COLOR_SURFACE, pressed);
}

static void inset(int32_t x, int32_t y, int32_t width, int32_t height, uint32_t color) {
    fill(x, y, width, height, color);
    fill(x - 1, y - 1, width + 2, 1, COLOR_SURFACE_BORDER);
    fill(x - 1, y - 1, 1, height + 2, COLOR_SURFACE_BORDER);
    fill(x - 1, y + height, width + 2, 1, COLOR_SURFACE_BORDER);
    fill(x + width, y - 1, 1, height + 2, COLOR_SURFACE_BORDER);
}

static int visible_rows(void) {
    int reserved = STATUS_H + 2 + (prompt_mode ? PROMPT_H + 2 : 0);
    int height = window.height - LIST_TOP - reserved;
    return height > 0 ? height / ROW_H : 0;
}

static int picker_mode(void) {
    return picker_token || open_token;
}

static void clamp_scroll(void) {
    int rows = visible_rows();
    int maximum = entry_count > rows ? entry_count - rows : 0;
    if (maximum < 0) maximum = 0;
    if (first_row < 0) first_row = 0;
    if (first_row > maximum) first_row = maximum;
}

static void show_selection(void) {
    int rows = visible_rows();
    if (selected_entry < first_row) first_row = selected_entry;
    if (selected_entry >= first_row + rows) first_row = selected_entry - rows + 1;
    clamp_scroll();
}

static void ensure_sizes(void) {
    for (int i = 0; i < entry_count; i++) {
        if (entries[i].type & FS_ATTR_DIRECTORY) continue;
        if (entries[i].size >= 0) continue;
        char path[FS_MAX_PATH];
        entries[i].size = item_path(i, path) ? sys_fs_read(path, 0, 0) : -1;
    }
}

static int entry_compare(const entry_t* a, const entry_t* b) {
    int ad = (a->type & FS_ATTR_DIRECTORY) != 0;
    int bd = (b->type & FS_ATTR_DIRECTORY) != 0;
    if (ad != bd) return ad ? -1 : 1;
    int result = 0;
    if (sort_mode == 2) {
        if (a->size < b->size) result = -1;
        else if (a->size > b->size) result = 1;
    } else if (sort_mode == 1) {
        char ta[12], tb[12];
        extension_label(a->name, ta, sizeof(ta));
        extension_label(b->name, tb, sizeof(tb));
        result = name_compare(ta, tb);
    }
    if (!result) result = name_compare(a->name, b->name);
    if (sort_descending) result = -result;
    return result;
}

static void sort_entries(void) {
    if (sort_mode == 2) ensure_sizes();
    for (int i = 1; i < entry_count; i++) {
        entry_t value = entries[i];
        int j = i - 1;
        while (j >= 0 && entry_compare(&entries[j], &value) > 0) {
            entries[j + 1] = entries[j];
            j--;
        }
        entries[j + 1] = value;
    }
}

static void set_sort(int mode) {
    if (sort_mode == mode) sort_descending = !sort_descending;
    else { sort_mode = mode; sort_descending = 0; }
    sort_entries();
    selected_entry = entry_count ? 0 : -1;
    first_row = 0;
    show_selection();
}

static int load_directory(const char* path) {
    char names[FS_MAX_FILES][FS_MAX_FILENAME];
    uint8_t types[FS_MAX_FILES];
    int count = sys_fs_list_dir(path, names, types);
    if (count < 0) {
        set_status("Cannot open directory.");
        return 0;
    }
    copy_text(current_dir, path, sizeof(current_dir));
    entry_count = 0;
    for (int i = 0; i < count && entry_count < FS_MAX_FILES; i++) {
        if (!(types[i] & FS_ATTR_DIRECTORY) && filter[0] && !has_suffix(names[i], filter))
            continue;
        copy_text(entries[entry_count].name, names[i], sizeof(entries[entry_count].name));
        entries[entry_count].type = types[i];
        entries[entry_count].size = -1;
        entry_count++;
    }
    sort_entries();
    selected_entry = entry_count ? 0 : -1;
    first_row = 0;
    last_clicked = -1;
    prompt_mode = 0;
    set_status("");
    return 1;
}

static void parent_directory(void) {
    char path[FS_MAX_PATH];
    copy_text(path, current_dir, sizeof(path));
    int length = 0;
    while (path[length]) length++;
    while (length > 1 && path[length - 1] != '/') length--;
    if (length > 1) length--;
    path[length] = '\0';
    if (!load_directory(path)) load_directory("/");
}

static void home_directory(void) {
    char path[FS_MAX_PATH];
    if (sys_fs_home(path, sizeof(path)) < 0) copy_text(path, "/", sizeof(path));
    load_directory(path);
}

static void refresh_directory(void) {
    load_directory(current_dir);
}

static void finish_picker(const char* path) {
    if (open_token) {
        (void)sys_file_open_result(open_token, path);
        open_token = 0;
    } else if (picker_token) {
        (void)sys_file_pick_result(picker_token, path);
        picker_token = 0;
    }
    picker_finished = 1;
    close_requested = 1;
}

static void launch_application(const char* path) {
    if (sys_app_launch(path, "") < 0) set_status("Cannot launch application.");
    else set_status("Application launched.");
}

static void open_with_application(const char* path) {
    if (has_suffix(path, ".BIN")) {
        launch_application(path);
    } else if (has_suffix(path, ".MID") || has_suffix(path, ".MIDI")) {
        if (sys_app_launch("/usr/bin/syndig.bin", path) < 0) set_status("Cannot launch Syndig.");
        else set_status("Opened in Syndig.");
    } else if (has_suffix(path, ".WAV") || has_suffix(path, ".MP3")) {
        if (sys_app_launch("/usr/bin/sound.bin", path) < 0) set_status("Cannot launch Sound Player.");
        else set_status("Opened in Sound Player.");
    } else if (has_suffix(path, ".TXT") || has_suffix(path, ".CFG") ||
               has_suffix(path, ".LOG") || has_suffix(path, ".MD")) {
        if (sys_app_launch("/usr/bin/notepad.bin", path) < 0) set_status("Cannot launch Notepad.");
        else set_status("Opened in Notepad.");
    } else if (has_suffix(path, ".LNK")) {
        struct { uint32_t magic; int32_t x, y; uint32_t icon; char target[FS_MAX_PATH]; char label[16]; } link;
        if (sys_fs_read(path, &link, sizeof(link)) == sizeof(link) &&
            link.magic == 0x314B5344 && !link.target[FS_MAX_PATH - 1] &&
            has_suffix(link.target, ".BIN"))
            launch_application(link.target);
        else set_status("Invalid shortcut.");
    } else {
        set_status("No application for this file.");
    }
}

static void activate_selected(void) {
    char path[FS_MAX_PATH];
    if (!selected_path(path)) return;
    if (is_directory(selected_entry)) {
        load_directory(path);
        return;
    }
    if (picker_mode()) {
        finish_picker(path);
        return;
    }
    open_with_application(path);
}

static void begin_new_folder(void) {
    prompt_mode = 1;
    prompt_text[0] = '\0';
    prompt_length = 0;
    set_status("");
    clamp_scroll();
}

static void begin_delete(void) {
    if (selected_entry < 0 || selected_entry >= entry_count) {
        set_status("Nothing selected.");
        return;
    }
    if (is_directory(selected_entry)) {
        set_status("Cannot delete folders.");
        return;
    }
    prompt_mode = 2;
    copy_text(prompt_text, entries[selected_entry].name, sizeof(prompt_text));
    prompt_length = 0;
    while (prompt_text[prompt_length]) prompt_length++;
    clamp_scroll();
}

static void execute_prompt(void) {
    if (prompt_mode == 1) {
        if (!prompt_text[0]) {
            set_status("Enter a folder name.");
            return;
        }
        char path[FS_MAX_PATH];
        join_path(current_dir, prompt_text, path);
        if (sys_fs_mkdir(path) == 0) {
            set_status("Folder created.");
            prompt_mode = 0;
            load_directory(current_dir);
        } else {
            set_status("Cannot create folder.");
        }
    } else if (prompt_mode == 2) {
        char path[FS_MAX_PATH];
        if (!selected_path(path)) {
            prompt_mode = 0;
            return;
        }
        if (sys_fs_delete(path) == 0) {
            set_status("Deleted.");
            prompt_mode = 0;
            load_directory(current_dir);
        } else {
            set_status("Cannot delete file.");
        }
    }
}

static void prompt_key(uint8_t key) {
    if (key == KEY_ESCAPE) {
        prompt_mode = 0;
        set_status("");
        clamp_scroll();
        return;
    }
    if (key == '\n') {
        execute_prompt();
        return;
    }
    if (prompt_mode != 1) return;
    if (key == '\b') {
        if (prompt_length) prompt_text[--prompt_length] = '\0';
        return;
    }
    if (key >= ' ' && key <= '~' && key != '/' && prompt_length < FS_MAX_FILENAME - 1) {
        prompt_text[prompt_length++] = (char)key;
        prompt_text[prompt_length] = '\0';
    }
}

static void copy_path(void) {
    char path[FS_MAX_PATH];
    if (!selected_path(path)) {
        set_status("Nothing selected.");
        return;
    }
    int length = 0;
    while (path[length]) length++;
    if (sys_clipboard_set(path, (uint32_t)length) == length) set_status("Path copied.");
    else set_status("Clipboard write failed.");
}

static void draw_icon(int index, int x, int y) {
    if (is_directory(index)) {
        fill(x, y + 3, 14, 9, 0x00D8A84E);
        fill(x, y + 2, 6, 2, 0x00D8A84E);
        fill(x + 1, y + 5, 12, 6, 0x00E8C36A);
    } else {
        fill(x + 3, y + 2, 9, 12, 0x00A9B4C8);
        fill(x + 4, y + 3, 7, 10, 0x00C8D2E4);
        fill(x + 9, y + 2, 3, 3, 0x008A95A8);
    }
}

static void draw_sort_label(int mode, int x, const char* text_value) {
    char value[24];
    copy_text(value, text_value, sizeof(value));
    int length = 0;
    while (value[length]) length++;
    if (sort_mode == mode && length + 2 < (int)sizeof(value)) {
        value[length++] = ' ';
        value[length++] = sort_descending ? 'v' : '^';
        value[length] = '\0';
    }
    label(x, 85, value, sort_mode == mode ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
}

static void draw_window(void) {
    if (!window_handle) return;
    int width = window.width;
    int height = window.height;
    int rows = visible_rows();
    int bottom = LIST_TOP + rows * ROW_H;
    fill(0, 18, width, height - 18, COLOR_MODERN_BG);
    fill(0, 18, width, 62, COLOR_SURFACE);
    fill(0, 80, width, height - 80, COLOR_MODERN_BG);

    button(8, TOOLBAR_Y, 52, 22, "Up", 0);
    button(64, TOOLBAR_Y, 52, 22, "Home", 0);
    button(120, TOOLBAR_Y, 64, 22, "Refresh", 0);
    button(188, TOOLBAR_Y, 72, 22, "New", 0);
    button(264, TOOLBAR_Y, 64, 22, "Delete", 0);
    button(332, TOOLBAR_Y, 64, 22, picker_mode() ? "Select" : "Open", 0);
    if (picker_mode()) button(400, TOOLBAR_Y, 64, 22, "Cancel", 0);

    inset(8, 56, width - 16, 18, COLOR_MODERN_BG);
    char path[61];
    int path_length = 0;
    while (current_dir[path_length]) path_length++;
    copy_text(path, current_dir + (path_length > 60 ? path_length - 60 : 0), sizeof(path));
    label(12, 61, path, COLOR_TEXT_PRIMARY);

    fill(8, 80, width - 16, 18, COLOR_SURFACE);
    draw_sort_label(0, 30, "Name");
    draw_sort_label(1, 282, "Type");
    draw_sort_label(2, width - 120, "Size");

    fill(8, LIST_TOP, width - 16, rows * ROW_H, COLOR_MODERN_BG);
    for (int row = 0; row < rows && first_row + row < entry_count; row++) {
        int index = first_row + row;
        int y = LIST_TOP + row * ROW_H;
        if (index == selected_entry) fill(8, y, width - 28, ROW_H, COLOR_TASKBAR_ITEM_ACT);
        else if (row & 1) fill(8, y, width - 28, ROW_H, COLOR_TITLEBAR_ACTIVE);
        uint32_t text_color = index == selected_entry ? COLOR_ACCENT : COLOR_TEXT_PRIMARY;
        draw_icon(index, 12, y + 2);
        label(32, y + 5, entries[index].name, text_color);
        char type[12];
        if (is_directory(index)) copy_text(type, "Folder", sizeof(type));
        else extension_label(entries[index].name, type, sizeof(type));
        label(282, y + 5, type, text_color);
        char size[16];
        if (is_directory(index)) copy_text(size, "-", sizeof(size));
        else {
            if (entries[index].size < 0) {
                char item[FS_MAX_PATH];
                entries[index].size = item_path(index, item) ? sys_fs_read(item, 0, 0) : -1;
            }
            format_size(entries[index].size, size, sizeof(size));
        }
        int size_length = 0;
        while (size[size_length]) size_length++;
        label(width - 28 - size_length * 8, y + 5, size, text_color);
    }
    if (!entry_count) label(14, LIST_TOP + 4, "This directory is empty.", COLOR_TEXT_MUTED);

    int scroll_x = width - 20;
    fill(scroll_x, LIST_TOP, 12, rows * ROW_H, COLOR_SURFACE);
    button(scroll_x, LIST_TOP, 12, 16, "^", 0);
    button(scroll_x, bottom - 16, 12, 16, "v", 0);
    int track = rows * ROW_H - 32;
    if (track > 0) {
        int thumb = entry_count > rows ? track * rows / entry_count : track;
        if (thumb < 10) thumb = 10;
        int offset = entry_count > rows ? (track - thumb) * first_row / (entry_count - rows) : 0;
        fill(scroll_x + 1, LIST_TOP + 16 + offset, 10, thumb, COLOR_ACCENT);
    }

    if (prompt_mode) {
        int prompt_y = height - STATUS_H - PROMPT_H;
        fill(8, prompt_y, width - 16, PROMPT_H, COLOR_SURFACE);
        fill(8, prompt_y, width - 16, 1, COLOR_SURFACE_BORDER);
        fill(8, prompt_y + PROMPT_H - 1, width - 16, 1, COLOR_SURFACE_BORDER);
        if (prompt_mode == 1) {
            label(14, prompt_y + 8, "New folder:", COLOR_TEXT_PRIMARY);
            label(14 + 11 * 8, prompt_y + 8, prompt_text, COLOR_ACCENT);
            int caret = 14 + 11 * 8 + prompt_length * 8;
            fill(caret, prompt_y + 7, 1, 10, COLOR_TEXT_PRIMARY);
        } else {
            label(14, prompt_y + 8, "Delete", COLOR_TEXT_PRIMARY);
            label(14 + 7 * 8, prompt_y + 8, prompt_text, COLOR_ACCENT);
            int x = 14 + 7 * 8;
            int n = 0;
            while (prompt_text[n]) n++;
            label(x + n * 8, prompt_y + 8, "? Enter=yes Esc=no", COLOR_TEXT_MUTED);
        }
    }

    int status_y = height - STATUS_H;
    fill(0, status_y, width, STATUS_H, COLOR_SURFACE);
    fill(0, status_y, width, 1, COLOR_SURFACE_BORDER);
    char count[24];
    int value = entry_count;
    char reverse[8];
    int n = 0, i = 0;
    if (!value) count[i++] = '0';
    while (value) { reverse[n++] = (char)('0' + value % 10); value /= 10; }
    while (n) count[i++] = reverse[--n];
    copy_text(count + i, " items", sizeof(count) - i);
    label(10, status_y + 7, count, COLOR_TEXT_PRIMARY);
    if (status_text[0]) {
        label(110, status_y + 7, status_text, COLOR_TEXT_PRIMARY);
    } else if (selected_entry >= 0 && selected_entry < entry_count) {
        char detail[60];
        copy_text(detail, entries[selected_entry].name, sizeof(detail));
        int length = 0;
        while (detail[length]) length++;
        if (length + 3 < (int)sizeof(detail)) {
            detail[length++] = ' ';
            detail[length++] = ' ';
            detail[length] = '\0';
        }
        char type[12];
        if (is_directory(selected_entry)) copy_text(type, "Folder", sizeof(type));
        else extension_label(entries[selected_entry].name, type, sizeof(type));
        uint32_t used = 0;
        while (detail[used] && used + 1 < sizeof(detail)) used++;
        copy_text(detail + used, type, sizeof(detail) - used);
        label(110, status_y + 7, detail, COLOR_TEXT_MUTED);
    } else {
        label(110, status_y + 7, "Enter: open   Backspace: up   N: new   Del: delete", COLOR_TEXT_MUTED);
    }
    (void)sys_window_present(window_handle);
}

static void handle_key(uint8_t key) {
    if (prompt_mode) {
        prompt_key(key);
        return;
    }
    int rows = visible_rows();
    if (key == KEY_DOWN) {
        if (selected_entry + 1 < entry_count) selected_entry++;
        show_selection();
    } else if (key == KEY_UP) {
        if (selected_entry > 0) selected_entry--;
        show_selection();
    } else if (key == KEY_PAGE_DOWN || key == KEY_PAGE_UP) {
        int step = key == KEY_PAGE_DOWN ? rows : -rows;
        selected_entry += step;
        if (selected_entry < 0) selected_entry = entry_count ? 0 : -1;
        if (selected_entry >= entry_count) selected_entry = entry_count - 1;
        show_selection();
    } else if (key == KEY_HOME) {
        selected_entry = entry_count ? 0 : -1;
        show_selection();
    } else if (key == KEY_END) {
        selected_entry = entry_count - 1;
        show_selection();
    } else if (key == '\n') {
        activate_selected();
    } else if (key == '\b') {
        parent_directory();
    } else if (key == KEY_REFRESH) {
        refresh_directory();
    } else if (key == KEY_DELETE) {
        begin_delete();
    } else if (key == 'n' || key == 'N') {
        begin_new_folder();
    } else if (key == 's' || key == 'S') {
        set_sort((sort_mode + 1) % 3);
    } else if (key == 3) {
        copy_path();
    } else if (key == KEY_ESCAPE) {
        if (picker_mode()) finish_picker("");
        else { set_status(""); prompt_mode = 0; }
    }
}

static void handle_mouse(int32_t x, int32_t y, uint8_t buttons) {
    if (!(buttons & 1)) return;
    if (prompt_mode) return;
    if (y >= TOOLBAR_Y && y < TOOLBAR_Y + 22) {
        if (x >= 8 && x < 60) parent_directory();
        else if (x >= 64 && x < 116) home_directory();
        else if (x >= 120 && x < 184) refresh_directory();
        else if (x >= 188 && x < 260) begin_new_folder();
        else if (x >= 264 && x < 328) begin_delete();
        else if (x >= 332 && x < 396) activate_selected();
        else if (picker_mode() && x >= 400 && x < 464) finish_picker("");
        return;
    }
    if (y >= 80 && y < 98) {
        if (x >= 8 && x < 280) set_sort(0);
        else if (x >= 280 && x < 430) set_sort(1);
        else if (x >= 430 && x < window.width - 8) set_sort(2);
        return;
    }
    int rows = visible_rows();
    int bottom = LIST_TOP + rows * ROW_H;
    if (x >= window.width - 20 && x < window.width - 4 && y >= LIST_TOP && y < bottom) {
        if (y < LIST_TOP + 16) first_row--;
        else if (y >= bottom - 16) first_row++;
        else {
            int track = rows * ROW_H - 32;
            if (track > 0) {
                int thumb = entry_count > rows ? track * rows / entry_count : track;
                if (thumb < 10) thumb = 10;
                int offset = (track - thumb) * first_row / (entry_count > rows ? entry_count - rows : 1);
                int value = y - (LIST_TOP + 16) - offset;
                if (value < 0) first_row -= rows;
                else if (value >= thumb) first_row += rows;
            }
        }
        clamp_scroll();
        last_clicked = -1;
        return;
    }
    if (x < 8 || x >= window.width - 20 || y < LIST_TOP || y >= bottom) return;
    int index = first_row + (y - LIST_TOP) / ROW_H;
    if (index < 0 || index >= entry_count) return;
    selected_entry = index;
    uint32_t now = sys_get_ticks();
    if (last_clicked == index && now - last_click_tick <= 40) {
        last_clicked = -1;
        activate_selected();
    } else {
        last_clicked = index;
        last_click_tick = now;
    }
    show_selection();
}

static void set_title(void) {
    const char* title = open_token ? "Open File" : picker_token ? "Select a program" : "Files";
    uint32_t i = 0;
    while (title[i] && i + 1 < USER_WINDOW_TITLE_MAX) { window.title[i] = title[i]; i++; }
    window.title[i] = '\0';
}

static int parse_token(const char* value, uint32_t* token) {
    uint32_t result = 0;
    int digits = 0;
    while (*value >= '0' && *value <= '9') {
        result = result * 10 + (uint32_t)(*value - '0');
        value++;
        digits++;
    }
    *token = result;
    return digits != 0;
}

static int prefix_match(const char* value, const char* prefix, const char** rest) {
    int i = 0;
    while (prefix[i] && value[i] == prefix[i]) i++;
    if (prefix[i]) return 0;
    *rest = value + i;
    return 1;
}

void user_main(const char* arguments) {
    window_handle = 0;
    close_requested = 0;
    picker_token = 0;
    open_token = 0;
    picker_finished = 0;
    prompt_mode = 0;
    sort_mode = 0;
    sort_descending = 0;
    filter[0] = '\0';
    status_text[0] = '\0';
    selected_entry = -1;
    entry_count = 0;

    const char* rest = 0;
    char start[FS_MAX_PATH];
    copy_text(start, "", sizeof(start));
    if (arguments && prefix_match(arguments, "--pick-open ", &rest)) {
        if (!parse_token(rest, &open_token)) open_token = 0;
        user_file_open_info_t info;
        if (!open_token || sys_file_open_info(open_token, &info) < 0) {
            if (open_token) (void)sys_file_open_result(open_token, "");
            return;
        }
        copy_text(start, info.directory, sizeof(start));
        copy_text(filter, info.filter, sizeof(filter));
    } else if (arguments && prefix_match(arguments, "--pick-bin ", &rest)) {
        if (!parse_token(rest, &picker_token)) picker_token = 0;
        copy_text(filter, ".BIN", sizeof(filter));
        copy_text(start, "/usr/bin", sizeof(start));
    } else {
        (void)sys_fs_getcwd(start, sizeof(start));
        if (arguments) {
            while (*arguments == ' ') arguments++;
            if (*arguments) copy_text(start, arguments, sizeof(start));
        }
    }

    if (!load_directory(start)) load_directory("/");

    window.x = 80;
    window.y = 60;
    window.width = 640;
    window.height = 440;
    set_title();
    int32_t handle = sys_window_create(&window);
    if (handle < 0) {
        if (open_token) (void)sys_file_open_result(open_token, "");
        if (picker_token) (void)sys_file_pick_result(picker_token, "");
        return;
    }
    window_handle = (uint32_t)handle;

    user_window_draw_t resizable = {0};
    resizable.operation = USER_WINDOW_RESIZABLE;
    resizable.pressed = 1;
    (void)sys_window_draw(window_handle, &resizable);

    draw_window();
    while (!close_requested) {
        user_window_event_t event;
        int dirty = 0;
        sys_yield();
        while (sys_window_poll(window_handle, &event) == 1) {
            if (event.type == USER_WINDOW_EVENT_CLOSE) {
                close_requested = 1;
                break;
            }
            if (event.type == USER_WINDOW_EVENT_REDRAW) {
                window.x = event.x;
                window.y = event.y;
                if (event.buttons) window.width = (int32_t)event.buttons;
                if (event.key) window.height = (int32_t)event.key;
                clamp_scroll();
                dirty = 1;
            } else if (event.type == USER_WINDOW_EVENT_KEY) {
                handle_key((uint8_t)event.key);
                dirty = 1;
            } else if (event.type == USER_WINDOW_EVENT_MOUSE) {
                handle_mouse(event.x, event.y, event.buttons);
                dirty = 1;
            }
        }
        if (!close_requested && dirty) draw_window();
    }
    if (open_token && !picker_finished) (void)sys_file_open_result(open_token, "");
    if (picker_token && !picker_finished) (void)sys_file_pick_result(picker_token, "");
    (void)sys_window_close(window_handle);
}
