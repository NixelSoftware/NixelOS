#include "../../system/graphics/wm/theme.h"
#include "../../kernel/types.h"
#include "../../kernel/fs.h"
#include "../../system/user/sys_api.h"
#include "../../system/utf8.h"

#define NOTE_MAX_CHARS 8192
#define NOTE_CHAR_W 8
#define NOTE_LINE_H 10
#define NOTE_MARGIN 6
#define NOTE_STATUS_H 14
#define NOTE_MENU_Y 24
#define NOTE_MENU_H 18
#define NOTE_MENU_X 4
#define NOTE_MENU_W 196
#define NOTE_MENU_ITEM_H 20
#define NOTE_MENU_ITEMS 4
#define NOTE_TOP 46
#define NOTE_TEXT_X 12
#define NOTE_TEXT_Y 52
#define NOTE_CHUNK 63

#define NOTE_KEY_LEFT 0x4B
#define NOTE_KEY_RIGHT 0x4D
#define NOTE_KEY_UP 0x48
#define NOTE_KEY_DOWN 0x50
#define NOTE_KEY_HOME 0x47
#define NOTE_KEY_END 0x4F
#define NOTE_KEY_ESCAPE 0x01

static user_window_desc_t window;
static uint32_t window_handle;
static uint8_t close_requested;
static char text[NOTE_MAX_CHARS];
static int text_length;
static int cursor;
static int selection_anchor;
static uint8_t selecting;
static int first_line;
static uint8_t menu_open;
static uint32_t open_token;
static char path[FS_MAX_PATH];
static char status[48];
static char paste_buffer[USER_CLIPBOARD_MAX];

static void copy_text(char* out, const char* in, uint32_t capacity) {
    uint32_t i = 0;
    while (in[i] && i + 1 < capacity) { out[i] = in[i]; i++; }
    out[i] = '\0';
}

static void join_path(const char* base, const char* name, char* out) {
    uint32_t n = 0;
    while (base[n] && n + 1 < FS_MAX_PATH) { out[n] = base[n]; n++; }
    if (n && out[n - 1] != '/' && n + 1 < FS_MAX_PATH) out[n++] = '/';
    uint32_t i = 0;
    while (name[i] && n + 1 < FS_MAX_PATH) out[n++] = name[i++];
    out[n] = '\0';
}

static void set_status(const char* text_value) {
    copy_text(status, text_value, sizeof(status));
}

static void directory_of(const char* file, char* out, uint32_t capacity) {
    uint32_t length = 0;
    while (file[length]) length++;
    while (length > 1 && file[length - 1] != '/') length--;
    if (length > 1) length--;
    if (!length) { copy_text(out, "/", capacity); return; }
    uint32_t i = 0;
    while (i < length && i + 1 < capacity) { out[i] = file[i]; i++; }
    out[i] = '\0';
}

static const char* file_name(void) {
    const char* name = path;
    for (const char* p = path; *p; p++)
        if (*p == '/') name = p + 1;
    return name;
}

static uint8_t has_selection(void) {
    return selecting && selection_anchor != cursor;
}

static int selection_start(void) {
    if (!selecting) return cursor;
    return selection_anchor < cursor ? selection_anchor : cursor;
}

static int selection_end(void) {
    if (!selecting) return cursor;
    return selection_anchor > cursor ? selection_anchor : cursor;
}

static void delete_range(int start, int end) {
    if (start < 0) start = 0;
    if (end > text_length) end = text_length;
    if (start >= end) return;
    for (int i = end; i <= text_length; i++)
        text[start + i - end] = text[i];
    text_length -= end - start;
    cursor = start;
    selection_anchor = start;
    selecting = 0;
}

static int insert_char(char c) {
    if (text_length >= NOTE_MAX_CHARS - 1) return 0;
    for (int i = text_length; i >= cursor; i--)
        text[i + 1] = text[i];
    text[cursor++] = c;
    text_length++;
    selecting = 0;
    return 1;
}

static void copy_selection(void) {
    int start = selection_start();
    int end = selection_end();
    if (start == end)
        (void)sys_clipboard_set(text, (uint32_t)text_length);
    else
        (void)sys_clipboard_set(text + start, (uint32_t)(end - start));
}

static void cut_selection(void) {
    copy_selection();
    if (has_selection())
        delete_range(selection_start(), selection_end());
    else {
        text_length = 0;
        text[0] = '\0';
        cursor = 0;
        selection_anchor = 0;
        selecting = 0;
        first_line = 0;
    }
}

static void paste_clipboard(void) {
    if (has_selection())
        delete_range(selection_start(), selection_end());
    int32_t total = sys_clipboard_get(paste_buffer, sizeof(paste_buffer) - 1);
    if (total < 0) return;
    uint32_t count = (uint32_t)total < sizeof(paste_buffer) - 1
        ? (uint32_t)total : sizeof(paste_buffer) - 1;
    for (uint32_t i = 0; i < count; i++)
        if (!insert_char(paste_buffer[i])) break;
    selecting = 0;
}

static void cursor_position(int* row, int* column) {
    *row = 0;
    *column = 0;
    for (int i = 0; i < cursor && i < text_length; i++) {
        if (text[i] == '\n') {
            (*row)++;
            *column = 0;
        } else if (!utf8_is_continuation((unsigned char)text[i])) {
            (*column)++;
        }
    }
}

static int index_for(int target_row, int target_column) {
    int row = 0;
    int column = 0;
    for (int i = 0; i < text_length; i++) {
        if (row == target_row && column == target_column) return i;
        if (text[i] == '\n') {
            if (row == target_row) return i;
            row++;
            column = 0;
        } else if (!utf8_is_continuation((unsigned char)text[i])) {
            column++;
        }
    }
    return text_length;
}

static int line_start(int line) {
    int row = 0;
    for (int i = 0; i < text_length; i++) {
        if (row == line) return i;
        if (text[i] == '\n') row++;
    }
    return text_length;
}

static int32_t content_h(void) {
    return window.height - NOTE_TOP - NOTE_STATUS_H - NOTE_MARGIN;
}

static int32_t content_w(void) {
    return window.width - NOTE_MARGIN * 2;
}

static int visible_lines(void) {
    int32_t height = content_h() - (NOTE_TEXT_Y - NOTE_TOP);
    return height > 0 ? (int)(height / NOTE_LINE_H) : 0;
}

static void ensure_cursor_visible(void) {
    int row;
    int column;
    int lines = visible_lines();
    if (lines <= 0) return;
    cursor_position(&row, &column);
    (void)column;
    if (row < first_line) first_line = row;
    if (row >= first_line + lines) first_line = row - lines + 1;
    if (first_line < 0) first_line = 0;
}

static int index_at(int32_t x, int32_t y) {
    int column = (x - NOTE_TEXT_X) / NOTE_CHAR_W;
    int row = (y - NOTE_TEXT_Y) / NOTE_LINE_H + first_line;
    if (column < 0) column = 0;
    if (row < 0) row = 0;
    return index_for(row, column);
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

static void draw_selection(void) {
    int start = selection_start();
    int end = selection_end();
    if (start == end) return;
    int row = 0;
    int column = 0;
    int lines = visible_lines();
    for (int i = 0; i < end; i++) {
        if (i >= start && text[i] != '\n' && row >= first_line && row < first_line + lines) {
            int32_t px = NOTE_TEXT_X + column * NOTE_CHAR_W;
            int32_t py = NOTE_TEXT_Y + (row - first_line) * NOTE_LINE_H;
            if (px + NOTE_CHAR_W <= NOTE_TEXT_X + content_w() &&
                py + NOTE_LINE_H <= NOTE_TOP + content_h())
                fill(px, py, NOTE_CHAR_W, NOTE_LINE_H, COLOR_SELECTION);
        }
        if (text[i] == '\n') {
            row++;
            column = 0;
        } else {
            column++;
        }
    }
}

static void draw_text_lines(void) {
    int i = line_start(first_line);
    int row = 0;
    int lines = visible_lines();
    while (i < text_length && row < lines) {
        int end = i;
        while (end < text_length && text[end] != '\n') end++;
        int column = 0;
        int j = i;
        while (j < end) {
            int count = end - j;
            if (count > NOTE_CHUNK) {
                count = NOTE_CHUNK;
                while (count > 1 && utf8_is_continuation((unsigned char)text[j + count])) count--;
            }
            char chunk[NOTE_CHUNK + 1];
            for (int k = 0; k < count; k++) chunk[k] = text[j + k];
            chunk[count] = '\0';
            if (column * NOTE_CHAR_W < content_w())
                label(NOTE_TEXT_X + column * NOTE_CHAR_W,
                      NOTE_TEXT_Y + row * NOTE_LINE_H, chunk, COLOR_TEXT_PRIMARY);
            for (int k = 0; k < count; k++)
                if (!utf8_is_continuation((unsigned char)chunk[k])) column++;
            j += count;
            if (column * NOTE_CHAR_W >= content_w()) break;
        }
        if (end >= text_length) break;
        i = end + 1;
        row++;
    }
}

static void draw_caret(void) {
    int row;
    int column;
    cursor_position(&row, &column);
    if (row < first_line || row >= first_line + visible_lines()) return;
    if (column * NOTE_CHAR_W >= content_w()) return;
    fill(NOTE_TEXT_X + column * NOTE_CHAR_W,
         NOTE_TEXT_Y + (row - first_line) * NOTE_LINE_H,
         1, NOTE_LINE_H, COLOR_TEXT_PRIMARY);
}

static void draw_menu(void) {
    fill(0, NOTE_MENU_Y, window.width, NOTE_MENU_H, COLOR_SURFACE);
    fill(0, NOTE_MENU_Y + NOTE_MENU_H - 1, window.width, 1, COLOR_SURFACE_BORDER);
    if (menu_open)
        fill(NOTE_MENU_X, NOTE_MENU_Y + 1, 44, NOTE_MENU_H - 2, COLOR_TASKBAR_ITEM_ACT);
    label(NOTE_MENU_X + 6, NOTE_MENU_Y + 5, "File",
          menu_open ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
    if (!menu_open) return;

    int x = NOTE_MENU_X;
    int y = NOTE_MENU_Y + NOTE_MENU_H;
    int width = NOTE_MENU_W;
    int height = NOTE_MENU_ITEMS * NOTE_MENU_ITEM_H + 4;
    fill(x + 2, y + 2, width, height, 0x00000000);
    fill(x, y, width, height, COLOR_SURFACE);
    fill(x, y, width, 1, COLOR_SURFACE_BORDER);
    fill(x, y + height - 1, width, 1, COLOR_SURFACE_BORDER);
    fill(x, y, 1, height, COLOR_SURFACE_BORDER);
    fill(x + width - 1, y, 1, height, COLOR_SURFACE_BORDER);

    const char* items[NOTE_MENU_ITEMS] = { "New", "Open...", "Save", "Close" };
    const char* shortcuts[NOTE_MENU_ITEMS] = { "Ctrl+N", "Ctrl+O", "Ctrl+S", "" };
    for (int i = 0; i < NOTE_MENU_ITEMS; i++) {
        int iy = y + 2 + i * NOTE_MENU_ITEM_H;
        label(x + 10, iy + 6, items[i], COLOR_TEXT_PRIMARY);
        if (shortcuts[i][0]) label(x + 110, iy + 6, shortcuts[i], COLOR_TEXT_MUTED);
    }
}

static void draw_window(void) {
    if (!window_handle) return;
    fill(0, 0, window.width, window.height, COLOR_MODERN_BG);
    fill(NOTE_MARGIN, NOTE_TOP, content_w(), content_h(), COLOR_MODERN_BG);
    fill(NOTE_MARGIN - 1, NOTE_TOP - 1, content_w() + 2, 1, COLOR_SURFACE_BORDER);
    fill(NOTE_MARGIN - 1, NOTE_TOP - 1, 1, content_h() + 2, COLOR_SURFACE_BORDER);
    fill(NOTE_MARGIN - 1, NOTE_TOP + content_h(), content_w() + 2, 1, COLOR_SURFACE_BORDER);
    fill(NOTE_MARGIN + content_w(), NOTE_TOP - 1, 1, content_h() + 2, COLOR_SURFACE_BORDER);
    draw_selection();
    draw_text_lines();
    draw_caret();
    label(NOTE_MARGIN + 2, window.height - NOTE_STATUS_H + 3, status, COLOR_TEXT_MUTED);
    const char* name = file_name();
    int name_length = 0;
    while (name[name_length]) name_length++;
    if (name[0])
        label(window.width - NOTE_MARGIN - name_length * NOTE_CHAR_W,
              window.height - NOTE_STATUS_H + 3, name, COLOR_TEXT_MUTED);
    draw_menu();
    (void)sys_window_present(window_handle);
}

static void save_file(void) {
    int result = sys_fs_write(path, text, (uint32_t)text_length);
    set_status(result >= 0 ? "Saved" : "Save failed");
}

static void load_file(void) {
    int bytes = sys_fs_read(path, text, NOTE_MAX_CHARS - 1);
    if (bytes < 0) {
        text_length = 0;
        text[0] = '\0';
        set_status("New file");
    } else {
        text_length = bytes;
        text[text_length] = '\0';
        set_status("");
    }
    cursor = text_length;
    selection_anchor = cursor;
    selecting = 0;
    first_line = 0;
    ensure_cursor_visible();
}

static void new_file(void) {
    text_length = 0;
    text[0] = '\0';
    cursor = 0;
    selection_anchor = 0;
    selecting = 0;
    first_line = 0;
    set_status("New");
}

static void select_all(void) {
    selection_anchor = 0;
    cursor = text_length;
    selecting = 1;
    ensure_cursor_visible();
}

static void start_open_dialog(void) {
    if (open_token) {
        set_status("Open dialog is already active");
        return;
    }
    char directory[FS_MAX_PATH];
    directory_of(path, directory, sizeof(directory));
    uint32_t token = (uint32_t)sys_file_open_start(directory, "");
    if (!token) {
        set_status("Cannot open file dialog");
        return;
    }
    open_token = token;
    set_status("Choose a file...");
}

static void menu_action(int item) {
    menu_open = 0;
    if (item == 0) {
        new_file();
        set_status("New");
    } else if (item == 1) {
        start_open_dialog();
    } else if (item == 2) {
        save_file();
    } else if (item == 3) {
        close_requested = 1;
    }
}

static int handle_menu_mouse(int32_t x, int32_t y) {
    if (y >= NOTE_MENU_Y && y < NOTE_MENU_Y + NOTE_MENU_H &&
        x >= NOTE_MENU_X && x < NOTE_MENU_X + 48) {
        menu_open = !menu_open;
        return 1;
    }
    if (!menu_open) return 0;
    int item_y = NOTE_MENU_Y + NOTE_MENU_H + 2;
    if (x >= NOTE_MENU_X && x < NOTE_MENU_X + NOTE_MENU_W &&
        y >= item_y && y < item_y + NOTE_MENU_ITEMS * NOTE_MENU_ITEM_H) {
        menu_action((y - item_y) / NOTE_MENU_ITEM_H);
    } else {
        menu_open = 0;
    }
    return 1;
}

static void handle_key(uint8_t key) {
    if (menu_open) {
        if (key == NOTE_KEY_ESCAPE) menu_open = 0;
        return;
    }
    uint32_t modifiers = sys_key_modifiers();
    uint8_t c = key;

    if (c == NOTE_KEY_ESCAPE) {
        set_status("");
        return;
    }
    if (c == 3) {
        copy_selection();
        set_status("Copied");
        return;
    }
    if (c == 24) {
        cut_selection();
        set_status("Cut");
        ensure_cursor_visible();
        return;
    }
    if (c == 22) {
        paste_clipboard();
        ensure_cursor_visible();
        return;
    }

    if (c == NOTE_KEY_LEFT || c == NOTE_KEY_RIGHT || c == NOTE_KEY_UP ||
        c == NOTE_KEY_DOWN || c == NOTE_KEY_HOME || c == NOTE_KEY_END) {
        int row;
        int column;
        int target = cursor;
        cursor_position(&row, &column);
        if (c == NOTE_KEY_LEFT) {
            if (target > 0) target = (int)utf8_prev_index(text, (unsigned)target);
        } else if (c == NOTE_KEY_RIGHT) {
            if (target < text_length) target = (int)utf8_next_index(text, (unsigned)target, (unsigned)text_length);
        } else if (c == NOTE_KEY_HOME) {
            while (target > 0 && text[target - 1] != '\n') target--;
        } else if (c == NOTE_KEY_END) {
            while (target < text_length && text[target] != '\n') target++;
        } else if (c == NOTE_KEY_UP) {
            if (row > 0) target = index_for(row - 1, column);
        } else {
            target = index_for(row + 1, column);
        }
        if (modifiers & USER_KEY_SHIFT) {
            if (!selecting) {
                selection_anchor = cursor;
                selecting = 1;
            }
        } else {
            selection_anchor = target;
            selecting = 0;
        }
        cursor = target;
        ensure_cursor_visible();
        return;
    }

    if ((modifiers & USER_KEY_CTRL) && c >= 'A' && c <= 'Z') c = (uint8_t)(c + 32);
    if (modifiers & USER_KEY_CTRL) {
        if (c == 's') { save_file(); return; }
        if (c == 'o') { start_open_dialog(); return; }
        if (c == 'n') { new_file(); return; }
        if (c == 'a') { select_all(); return; }
    }

    if (c == '\b') {
        if (has_selection())
            delete_range(selection_start(), selection_end());
        else if (cursor > 0)
            delete_range((int)utf8_prev_index(text, (unsigned)cursor), cursor);
        ensure_cursor_visible();
        return;
    }
    if (c == '\n' || (c >= ' ' && c <= '~') || c >= 0x80) {
        if (has_selection())
            delete_range(selection_start(), selection_end());
        (void)insert_char((char)c);
        ensure_cursor_visible();
    }
}

static void set_title(void) {
    const char* title = "Notepad";
    uint32_t i = 0;
    while (title[i] && i + 1 < USER_WINDOW_TITLE_MAX) { window.title[i] = title[i]; i++; }
    window.title[i] = '\0';
}

void user_main(const char* arguments) {
    char argument[FS_MAX_PATH];
    copy_text(argument, arguments ? arguments : "", sizeof(argument));
    uint32_t start = 0;
    while (argument[start] == ' ') start++;
    if (!argument[start]) {
        char home[FS_MAX_PATH];
        (void)sys_fs_home(home, sizeof(home));
        join_path(home, "Documents/note.txt", path);
    } else if (argument[start] == '/') {
        copy_text(path, argument + start, sizeof(path));
    } else {
        char cwd[FS_MAX_PATH];
        (void)sys_fs_getcwd(cwd, sizeof(cwd));
        join_path(cwd, argument + start, path);
    }

    load_file();

    window.x = 180;
    window.y = 90;
    window.width = 480;
    window.height = 320;
    set_title();
    int32_t handle = sys_window_create(&window);
    if (handle < 0) return;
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
                ensure_cursor_visible();
                dirty = 1;
            } else if (event.type == USER_WINDOW_EVENT_KEY) {
                handle_key((uint8_t)event.key);
                dirty = 1;
            } else if (event.type == USER_WINDOW_EVENT_MOUSE) {
                if (handle_menu_mouse(event.x, event.y)) {
                    dirty = 1;
                    continue;
                }
                if (event.buttons & 1) {
                    cursor = index_at(event.x, event.y);
                    selection_anchor = cursor;
                    selecting = 1;
                    ensure_cursor_visible();
                    dirty = 1;
                }
            } else if (event.type == USER_WINDOW_EVENT_MOUSE_MOVE) {
                if (menu_open) {
                    dirty = 1;
                    continue;
                }
                if (event.buttons & 1) {
                    cursor = index_at(event.x, event.y);
                    selecting = 1;
                    ensure_cursor_visible();
                    dirty = 1;
                }
            }
        }
        if (open_token) {
            char picked[FS_MAX_PATH];
            int32_t result = sys_file_open_poll(open_token, picked, sizeof(picked));
            if (result == 1) {
                copy_text(path, picked, sizeof(path));
                open_token = 0;
                load_file();
                set_status("Opened");
                dirty = 1;
            } else if (result == 2 || result < 0) {
                open_token = 0;
                set_status(result == 2 ? "Open cancelled" : "Open dialog failed");
                dirty = 1;
            }
        }
        if (!close_requested && dirty) draw_window();
    }
    if (open_token) (void)sys_file_open_cancel(open_token);
    (void)sys_window_close(window_handle);
}
