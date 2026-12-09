#include "installer.h"
#include "../wm/wm.h"
#include "../wm/theme.h"
#include "../fonts/univers85ebo_16.h"
#include "../image/png.h"
#include "../../i18n/i18n.h"
#include "i18n_ids.h"
#include "../../../kernel/fs.h"
#include "../../../kernel/users.h"
#include "../../../kernel/task.h"
#include "../../../kernel/drivers/power.h"
#include "../../../kernel/drivers/tpm.h"
#include "../../../kernel/drivers/display.h"
#include "../../../kernel/drivers/display/font.h"
#include "../../../kernel/hal/usb.h"

#define INSTALLER_MARKER "/etc/installer-mode"
#define INSTALLER_PAYLOAD "/usr/share/nixel/install.img"
#define INSTALL_START_LBA 2048u
#define MAX_DISKS 8
#define MAX_VISIBLE 6

typedef struct {
    char name[20];
    uint32_t sectors;
    int partitions;
    fs_install_target_t target;
} installer_disk_t;

enum { PAGE_LANGUAGE, PAGE_DISKS, PAGE_CONFIRM, PAGE_INSTALL, PAGE_DONE, PAGE_ERROR };

static Window window;
static installer_disk_t disks[MAX_DISKS];
static int disk_count, selected, scroll, page, armed, window_open, root_missing;
static volatile int install_state; 
static const char* install_error;
#define FLAG_MAX 8192
typedef struct { const char* locale; const char* label; const char* flag_path; } language_t;
static const language_t languages[] = {
    {"en",    "English",            "/usr/share/nixel/flags/en.png"},
    {"pt_BR", "Português (Brasil)", "/usr/share/nixel/flags/pt-br.png"},
    {"el",    "Ελληνικά",           "/usr/share/nixel/flags/el.png"},
    {"ru",    "Русский",            "/usr/share/nixel/flags/ru.png"},
    {"ar",    "العربية",            "/usr/share/nixel/flags/ar.png"},
    {"fa",    "فارسی",              "/usr/share/nixel/flags/fa.png"},
    {"he",    "עברית",              "/usr/share/nixel/flags/he.png"},
};
#define LANGUAGE_COUNT ((int)(sizeof(languages) / sizeof(languages[0])))
static uint8_t flag_png[LANGUAGE_COUNT][FLAG_MAX];
static int flag_length[LANGUAGE_COUNT];

static int text_length(const char* text) {
    int length = 0;
    while (text && text[length]) length++;
    return length;
}

static void text_copy(char* out, const char* in, int capacity) {
    int i = 0;
    while (in && in[i] && i < capacity - 1) { out[i] = in[i]; i++; }
    out[i] = 0;
}

static void number_text(char* out, uint32_t value) {
    char digits[12];
    int count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) *out++ = digits[--count];
    *out = 0;
}

static void size_text(char* out, uint32_t sectors) {
    uint32_t mib = sectors / 2048u;
    if (mib >= 1024u) {
        uint32_t gib = mib / 1024u, remainder = (mib % 1024u) * 10u / 1024u;
        char whole[12], part[12];
        number_text(whole, gib);
        number_text(part, remainder);
        int n = 0;
        while (whole[n]) { *out++ = whole[n++]; }
        *out++ = '.';
        n = 0;
        while (part[n]) { *out++ = part[n++]; }
        *out++ = ' ';
        *out++ = 'G'; *out++ = 'i'; *out++ = 'B'; *out = 0;
    } else {
        char whole[12];
        number_text(whole, mib);
        int n = 0;
        while (whole[n]) { *out++ = whole[n++]; }
        *out++ = ' ';
        *out++ = 'M'; *out++ = 'i'; *out++ = 'B'; *out = 0;
    }
}

static int content_x(void) {
    return SCREEN_WIDTH > 900 ? (SCREEN_WIDTH - 760) / 2 : 40;
}

static int content_width(void) {
    return SCREEN_WIDTH > 900 ? 760 : SCREEN_WIDTH - 80;
}

static int usable_bottom(void) {
    return SCREEN_HEIGHT - WM_TASKBAR_HEIGHT;
}

static void text(int32_t x, int32_t y, const char* value, uint32_t color) {
    draw_string(x, y, tr(value), color);
}

static void title(int32_t x, int32_t y, const char* value) {
    font1_draw_string_16(x, y, tr(value), COLOR_TEXT_PRIMARY);
}

static void button(int32_t x, int32_t y, int32_t w, const char* label, int enabled) {
    const char* shown = tr(label);
    display_fill_rect(x, y, w, 34, enabled ? COLOR_SURFACE : COLOR_MODERN_BG);
    display_fill_rect(x, y, w, 1, enabled ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    display_fill_rect(x, y + 33, w, 1, COLOR_SURFACE_BORDER);
    display_fill_rect(x, y, 1, 34, COLOR_SURFACE_BORDER);
    display_fill_rect(x + w - 1, y, 1, 34, COLOR_SURFACE_BORDER);
    int32_t tx = x + (w - text_utf8_length(shown) * 8) / 2;
    text(tx, y + 13, shown, enabled ? COLOR_TEXT_PRIMARY : COLOR_TEXT_MUTED);
}

static int hit(int32_t x, int32_t y, int32_t bx, int32_t by, int32_t bw, int32_t bh) {
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void scan_disks(void) {
    disk_count = 0;
    selected = -1;
    scroll = 0;
    root_missing = 0;
    if (user_uid() != USER_ROOT) { root_missing = 1; return; }
    usb_poll();
    for (unsigned d = 0; d < FS_DISK_COUNT && disk_count < MAX_DISKS; d++) {
        fs_block_info_t info;
        if (!fs_block_info(d, &info) || !info.sectors) continue;
        fs_install_target_t target;
        if (fs_install_probe(info.name, &target)) continue;
        installer_disk_t* disk = &disks[disk_count++];
        text_copy(disk->name, info.name, sizeof(disk->name));
        disk->sectors = info.sectors;
        disk->partitions = 0;
        for (unsigned p = 0; p < 4; p++)
            if (info.partitions[p].sectors) disk->partitions++;
        disk->target = target;
    }
    if (disk_count) selected = 0;
}

static void scan_disks(void);

static void load_flags(void) {
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        flag_length[i] = fs_read_file(languages[i].flag_path, flag_png[i], sizeof(flag_png[i]));
        if (flag_length[i] < 0) flag_length[i] = 0;
    }
}

static void language_card(int32_t x, int32_t y, int32_t w, int32_t h,
                          const char* locale, const char* label,
                          const uint8_t* png, int png_length) {
    int chosen = i18n_locale_is(locale);
    display_fill_rect(x, y, w, h, COLOR_SURFACE);
    display_fill_rect(x, y, w, chosen ? 3 : 1, chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    display_fill_rect(x, y + h - (chosen ? 3 : 1), w, chosen ? 3 : 1,
                      chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    display_fill_rect(x, y, chosen ? 3 : 1, h, chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    display_fill_rect(x + w - (chosen ? 3 : 1), y, chosen ? 3 : 1, h,
                      chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
    int32_t size = h > 200 ? 128 : (h >= 150 ? 64 : 48);
    int32_t fx = x + (w - size) / 2, fy = y + 24;
    if (png && png_length > 0) png_render(png, (uint32_t)png_length, fx, fy, size, size);
    else display_fill_rect(fx, fy, size, size, COLOR_MODERN_BG);
    int label_width = text_utf8_length(label) * 8;
    draw_string(x + (w - label_width) / 2, y + 44 + size, label,
                chosen ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
    if (chosen) {
        const char* selected = "Selected";
        int selected_width = text_utf8_length(selected) * 8;
        draw_string(x + (w - selected_width) / 2, y + 70 + size, selected, COLOR_TEXT_MUTED);
    }
}

/* Three columns; tall cards with big flags when the screen has room, compact otherwise. */
static void language_card_rect(int index, int32_t* x, int32_t* y, int32_t* w, int32_t* h) {
    int cx = content_x(), cw = content_width(), gap = 24, columns = LANGUAGE_COUNT > 6 ? 4 : 3;
    *w = (cw - gap * (columns - 1)) / columns;
    *h = usable_bottom() >= 640 ? 232 : 128;
    *x = cx + (index % columns) * (*w + gap);
    *y = 136 + (index / columns) * (*h + gap);
}

static void draw_language(void) {
    int cx = content_x();
    font1_draw_string_16(cx, 56, "Choose your language", COLOR_TEXT_PRIMARY);
    draw_string(cx, 82, "Escolha seu idioma / Επιλέξτε γλώσσα / Выберите язык", COLOR_TEXT_MUTED);
    draw_string(cx, 98, "اختر لغتك / زبان خود را انتخاب کنید / בחרו שפה", COLOR_TEXT_MUTED);
    for (int i = 0; i < LANGUAGE_COUNT; i++) {
        int32_t x, y, w, h;
        language_card_rect(i, &x, &y, &w, &h);
        language_card(x, y, w, h, languages[i].locale, languages[i].label,
                      flag_png[i], flag_length[i]);
    }
    draw_string(cx, usable_bottom() - 24, "Click a language / Clique em um idioma",
                COLOR_TEXT_MUTED);
}

static void choose_language(const char* name) {
    /* Developer builds (DEV_BUILD=1): picking Hebrew clears the TPM. */
    if (name[0] == 'h' && name[1] == 'e' && !name[2]) tpm_dev_clear();
    i18n_set_locale(name);
    i18n_apply_keymap();
    i18n_save_system();
    i18n_save_user();
    window.title = tr(TR_INSTALLER_TITLE);
    page = PAGE_DISKS;
    scan_disks();
    request_redraw();
}

static int row_y(int index) {
    return 138 + (index - scroll) * 62;
}

static void draw_disks(void) {
    int cx = content_x(), cw = content_width();
    title(cx, 40, TR_INSTALLER_TITLE);
    text(cx, 74, TR_INSTALLER_SUBTITLE, COLOR_TEXT_MUTED);

    if (root_missing) {
        text(cx, 130, TR_INSTALLER_ROOT_REQUIRED, COLOR_BTN_CLOSE);
    } else if (!disk_count) {
        text(cx, 130, TR_INSTALLER_NO_DISKS, COLOR_TEXT_PRIMARY);
        text(cx, 156, TR_INSTALLER_CONNECT_DISK, COLOR_TEXT_MUTED);
    } else {
        int visible = (usable_bottom() - 210) / 62;
        if (visible > MAX_VISIBLE) visible = MAX_VISIBLE;
        if (visible < 1) visible = 1;
        if (selected < scroll) scroll = selected;
        if (selected >= scroll + visible) scroll = selected - visible + 1;
        for (int i = scroll; i < disk_count && i < scroll + visible; i++) {
            installer_disk_t* disk = &disks[i];
            int y = row_y(i);
            int chosen = i == selected;
            display_fill_rect(cx, y, cw, 54, chosen ? COLOR_SELECTION : COLOR_SURFACE);
            display_fill_rect(cx, y, cw, 1, chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
            display_fill_rect(cx, y + 53, cw, 1, COLOR_SURFACE_BORDER);
            display_fill_rect(cx, y, 1, 54, chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
            display_fill_rect(cx + cw - 1, y, 1, 54, chosen ? COLOR_ACCENT : COLOR_SURFACE_BORDER);
            text(cx + 16, y + 9, disk->name, chosen ? COLOR_ACCENT : COLOR_TEXT_PRIMARY);
            char size[24];
            size_text(size, disk->sectors);
            text(cx + 16, y + 29, size, COLOR_TEXT_MUTED);
            char parts[48];
            if (disk->partitions) {
                char digits[12];
                number_text(digits, (uint32_t)disk->partitions);
                int n = 0;
                while (digits[n]) { parts[n] = digits[n]; n++; }
                parts[n++] = ' ';
                const char* word = disk->partitions == 1 ? tr(TR_INSTALLER_PARTITION) : tr(TR_INSTALLER_PARTITIONS);
                int m = 0;
                while (word[m]) { parts[n++] = word[m++]; }
                parts[n] = 0;
            } else {
                text_copy(parts, tr(TR_INSTALLER_EMPTY), sizeof(parts));
            }
            text(cx + cw - 16 - text_utf8_length(parts) * 8, y + 19, parts,
                 chosen ? COLOR_TEXT_PRIMARY : COLOR_TEXT_MUTED);
        }
        if (disk_count > visible) {
            text(cx, usable_bottom() - 96, TR_INSTALLER_SCROLL_HINT, COLOR_TEXT_MUTED);
        }
    }

    int by = usable_bottom() - 64;
    button(cx, by, 150, TR_INSTALLER_RESCAN, 1);
    button(cx + cw - 170, by, 170, TR_INSTALLER_CONTINUE, disk_count > 0);
    text(cx, usable_bottom() - 24, TR_INSTALLER_ERASE_HINT, COLOR_TEXT_MUTED);
}

static void draw_confirm(void) {
    int cx = content_x(), cw = content_width();
    title(cx, 40, TR_INSTALLER_CONFIRM_TITLE);
    installer_disk_t* disk = selected >= 0 ? &disks[selected] : 0;
    char size[24];
    if (disk) size_text(size, disk->sectors);

    text(cx, 82, TR_INSTALLER_TARGET_DISK, COLOR_TEXT_MUTED);
    text(cx + 168, 82, disk ? disk->name : TR_INSTALLER_NONE, COLOR_TEXT_PRIMARY);
    text(cx, 104, TR_INSTALLER_CAPACITY, COLOR_TEXT_MUTED);
    text(cx + 168, 104, size, COLOR_TEXT_PRIMARY);

    text(cx, 146, TR_INSTALLER_PARTITION_LAYOUT, COLOR_TEXT_MUTED);
    int bar_y = 170, bar_h = 36;
    display_fill_rect(cx, bar_y, cw, bar_h, COLOR_SURFACE);
    display_fill_rect(cx, bar_y, cw, 1, COLOR_SURFACE_BORDER);
    display_fill_rect(cx, bar_y + bar_h - 1, cw, 1, COLOR_SURFACE_BORDER);
    display_fill_rect(cx, bar_y, 1, bar_h, COLOR_SURFACE_BORDER);
    display_fill_rect(cx + cw - 1, bar_y, 1, bar_h, COLOR_SURFACE_BORDER);
    display_fill_rect(cx + 3, bar_y + 3, cw - 6, bar_h - 6, COLOR_ACCENT);
    text(cx + 12, bar_y + 13, TR_INSTALLER_BAR_LABEL, COLOR_MODERN_BG);
    text(cx, bar_y + bar_h + 8, TR_INSTALLER_LAYOUT_WARNING,
         COLOR_TEXT_MUTED);

    text(cx, 252, TR_INSTALLER_WARNING, COLOR_BTN_CLOSE);
    text(cx, 270, TR_INSTALLER_ERASE_WARNING,
         COLOR_TEXT_PRIMARY);
    if (text_length(INSTALLER_PAYLOAD) && !fs_access(INSTALLER_PAYLOAD, FS_ACCESS_READ)) {
        text(cx, 296, TR_INSTALLER_PAYLOAD_MISSING, COLOR_BTN_CLOSE);
    }

    int by = usable_bottom() - 64;
    button(cx, by, 120, TR_INSTALLER_BACK, 1);
    char action[48];
    if (armed) {
        text_copy(action, tr(TR_INSTALLER_CLICK_AGAIN), sizeof(action));
        int n = text_length(action);
        action[n++] = ' ';
        int m = 0;
        while (disk && disk->name[m] && n < (int)sizeof(action) - 1) action[n++] = disk->name[m++];
        action[n] = 0;
    } else {
        text_copy(action, TR_INSTALLER_ERASE_INSTALL, sizeof(action));
    }
    button(cx + cw - 300, by, 300, action, 1);
}

static void draw_install(void) {
    int cx = content_x(), cw = content_width();
    title(cx, 40, TR_INSTALLER_INSTALLING);
    installer_disk_t* disk = selected >= 0 ? &disks[selected] : 0;
    char line[96];
    text_copy(line, tr(TR_INSTALLER_WRITING), sizeof(line));
    int n = text_length(line);
    line[n++] = ' ';
    int m = 0;
    while (disk && disk->name[m]) line[n++] = disk->name[m++];
    line[n] = 0;
    text(cx, 80, line, COLOR_TEXT_PRIMARY);
    text(cx, 104, TR_INSTALLER_POWER_OFF, COLOR_TEXT_MUTED);

    uint32_t percent = fs_install_percent;
    if (percent > 100) percent = 100;
    int bar_y = 160, bar_h = 34;
    display_fill_rect(cx, bar_y, cw, bar_h, COLOR_SURFACE);
    display_fill_rect(cx, bar_y, cw, 1, COLOR_SURFACE_BORDER);
    display_fill_rect(cx, bar_y + bar_h - 1, cw, 1, COLOR_SURFACE_BORDER);
    display_fill_rect(cx, bar_y, 1, bar_h, COLOR_SURFACE_BORDER);
    display_fill_rect(cx + cw - 1, bar_y, 1, bar_h, COLOR_SURFACE_BORDER);
    if (percent) {
        int fill = (int)((uint64_t)(cw - 6) * percent / 100u);
        display_fill_rect(cx + 3, bar_y + 3, fill, bar_h - 6, COLOR_ACCENT);
    }
    char pct[16];
    number_text(pct, percent);
    int length = text_length(pct);
    pct[length] = '%'; pct[length + 1] = 0;
    text(cx + (cw - text_length(pct) * 8) / 2, bar_y + 13, pct,
         percent > 45 ? COLOR_MODERN_BG : COLOR_TEXT_PRIMARY);
}

static void draw_result(void) {
    int cx = content_x();
    int success = install_state == 2;
    title(cx, 40, success ? TR_INSTALLER_COMPLETE : TR_INSTALLER_FAILED);
    if (success) {
        text(cx, 90, TR_INSTALLER_SUCCESS, COLOR_TEXT_PRIMARY);
        text(cx, 118, TR_INSTALLER_REMOVE_MEDIA,
             COLOR_TEXT_MUTED);
        button(cx, usable_bottom() - 64, 170, TR_INSTALLER_REBOOT, 1);
    } else {
        text(cx, 90, install_error ? install_error : TR_INSTALLER_DID_NOT_FINISH,
             COLOR_BTN_CLOSE);
        text(cx, 118, TR_INSTALLER_INCOMPLETE,
             COLOR_TEXT_MUTED);
        button(cx, usable_bottom() - 64, 140, TR_INSTALLER_BACK, 1);
    }
}

static void draw(Window* win) {
    (void)win;
    if (page == PAGE_INSTALL && install_state != 1)
        page = install_state == 2 ? PAGE_DONE : PAGE_ERROR;
    display_fill_rect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_MODERN_BG);
    display_fill_rect(0, 0, SCREEN_WIDTH, 3, COLOR_ACCENT);
    if (page == PAGE_LANGUAGE) draw_language();
    else if (page == PAGE_DISKS) draw_disks();
    else if (page == PAGE_CONFIRM) draw_confirm();
    else if (page == PAGE_INSTALL) draw_install();
    else draw_result();
}

static int same_text(const char* a, const char* b) {
    if (!a || !b) return a == b;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static const char* error_id(const char* error) {
    if (!error) return TR_INSTALLER_DID_NOT_FINISH;
    if (same_text(error, "root required")) return TR_ERROR_ROOT_REQUIRED;
    if (same_text(error, "the boot disk or a mounted disk cannot be overwritten"))
        return TR_ERROR_BOOT_DISK_MOUNTED;
    if (same_text(error, "source is not a supported bootable Nixel disk image"))
        return TR_ERROR_SOURCE_INVALID;
    if (same_text(error, "target partition layout is invalid or too small"))
        return TR_ERROR_LAYOUT_INVALID;
    if (same_text(error, "could not generate a unique disk identity"))
        return TR_ERROR_IDENTITY_ENTROPY;
    if (same_text(error, "disk identity collision; retry the installation"))
        return TR_ERROR_IDENTITY_COLLISION;
    if (same_text(error, "target changed or was disconnected; select it again"))
        return TR_ERROR_TARGET_CHANGED;
    if (same_text(error, "installation cancelled")) return TR_ERROR_CANCELLED;
    if (same_text(error, "target write or read-back failed; disk may be incomplete"))
        return TR_ERROR_WRITE_FAILED;
    if (same_text(error, "source read failed; target is incomplete"))
        return TR_ERROR_SOURCE_READ;
    if (same_text(error, "installation cancelled; target is incomplete"))
        return TR_ERROR_CANCELLED_INCOMPLETE;
    return error;
}

static void write_target_locale(installer_disk_t* disk) {
    char device[24];
    text_copy(device, disk->name, sizeof(device));
    int length = text_length(device);
    if (length + 3 >= (int)sizeof(device)) return;
    device[length++] = 'p';
    device[length++] = '1';
    device[length] = 0;
    if (fs_mount(device, "/mnt")) return;
    const char* name = i18n_locale_name();
    int name_length = text_length(name);
    fs_write_file("/mnt/etc/locale", (const uint8_t*)name, (uint32_t)name_length);
    fs_unmount("/mnt");
}

static void install_worker(void* arg) {
    (void)arg;
    installer_disk_t* disk = selected >= 0 ? &disks[selected] : 0;
    if (!disk || disk->sectors <= INSTALL_START_LBA) {
        install_error = TR_INSTALLER_TOO_SMALL;
        install_state = 3;
        wm_invalidate_window(&window);
        task_exit();
    }
    uint32_t count = disk->sectors - INSTALL_START_LBA;
    const char* error = fs_install_nixel_at(&disk->target, INSTALLER_PAYLOAD,
                                            INSTALL_START_LBA, count);
    if (!error) write_target_locale(disk);
    install_error = error ? error_id(error) : 0;
    install_state = error ? 3 : 2;
    wm_invalidate_window(&window);
    task_exit();
}

static void progress_worker(void* arg) {
    (void)arg;
    uint32_t last = 0xFFFFFFFFu;
    while (install_state == 1) {
        uint32_t percent = fs_install_percent;
        if (percent != last) {
            last = percent;
            wm_invalidate_window(&window);
        }
        task_sleep_ms(150);
    }
    wm_invalidate_window(&window);
    task_exit();
}

static void start_install(void) {
    if (selected < 0 || !disks[selected].target.name[0]) return;
    if (!fs_access(INSTALLER_PAYLOAD, FS_ACCESS_READ)) {
        page = PAGE_ERROR;
        install_error = TR_INSTALLER_PAYLOAD_MISSING_SHORT;
        request_redraw();
        return;
    }
    page = PAGE_INSTALL;
    armed = 0;
    install_state = 1;
    install_error = 0;
    fs_install_percent = 0;
    if (task_create(install_worker, 0, "installer") < 0) {
        page = PAGE_ERROR;
        install_state = 3;
        install_error = TR_INSTALLER_TASK_FAILED;
    } else if (task_create(progress_worker, 0, "installer-ui") < 0) {
        
    }
    request_redraw();
}

static void mouse(Window* win, int32_t x, int32_t y, uint8_t buttons) {
    (void)win;
    if (!(buttons & 1)) return;
    int cx = content_x(), cw = content_width();
    if (page == PAGE_LANGUAGE) {
        for (int i = 0; i < LANGUAGE_COUNT; i++) {
            int32_t lx, ly, lw, lh;
            language_card_rect(i, &lx, &ly, &lw, &lh);
            if (hit(x, y, lx, ly, lw, lh)) { choose_language(languages[i].locale); break; }
        }
    } else if (page == PAGE_DISKS) {
        int visible = (usable_bottom() - 210) / 62;
        if (visible > MAX_VISIBLE) visible = MAX_VISIBLE;
        if (visible < 1) visible = 1;
        for (int i = scroll; i < disk_count && i < scroll + visible; i++) {
            if (hit(x, y, cx, row_y(i), cw, 54)) {
                selected = i;
                armed = 0;
                request_redraw();
                return;
            }
        }
        if (hit(x, y, cx, usable_bottom() - 64, 150, 34)) {
            scan_disks();
            request_redraw();
            return;
        }
        if (disk_count > 0 && hit(x, y, cx + cw - 170, usable_bottom() - 64, 170, 34)) {
            page = PAGE_CONFIRM;
            armed = 0;
            request_redraw();
        }
    } else if (page == PAGE_CONFIRM) {
        if (hit(x, y, cx, usable_bottom() - 64, 120, 34)) {
            page = PAGE_DISKS;
            armed = 0;
            request_redraw();
        } else if (hit(x, y, cx + cw - 300, usable_bottom() - 64, 300, 34)) {
            if (!armed) { armed = 1; request_redraw(); }
            else start_install();
        }
    } else if (page == PAGE_DONE && install_state == 2) {
        if (hit(x, y, cx, usable_bottom() - 64, 170, 34)) power_reboot();
    } else if (page == PAGE_ERROR || (page == PAGE_DONE && install_state == 3)) {
        if (hit(x, y, cx, usable_bottom() - 64, 140, 34)) {
            page = PAGE_DISKS;
            request_redraw();
        }
    }
}

static void key(Window* win, char c) {
    (void)win;
    if (page == PAGE_LANGUAGE) {
        if (c == '1' || c == 'e' || c == 'E') choose_language("en");
        else if (c == '2' || c == 'p' || c == 'P') choose_language("pt_BR");
        else if (c == '3' || c == 'g' || c == 'G') choose_language("el");
        else if (c == '4' || c == 'r' || c == 'R') choose_language("ru");
        else if (c == '5' || c == 'a' || c == 'A') choose_language("ar");
        else if (c == '6' || c == 'f' || c == 'F') choose_language("fa");
        else if (c == '7' || c == 'h' || c == 'H') choose_language("he");
        else if (c == '\r' || c == '\n' || c == ' ')
            choose_language(i18n_locale_name());
    } else if (page == PAGE_DISKS) {
        if (c == 'j' || c == 'J' || c == 's' || c == 'S') {
            if (selected + 1 < disk_count) selected++;
            request_redraw();
        } else if (c == 'k' || c == 'K' || c == 'w' || c == 'W') {
            if (selected > 0) selected--;
            request_redraw();
        } else if ((c == '\r' || c == '\n' || c == ' ') && disk_count > 0) {
            page = PAGE_CONFIRM;
            armed = 0;
            request_redraw();
        }
    } else if (page == PAGE_CONFIRM) {
        if (c == 27) {
            page = PAGE_DISKS;
            armed = 0;
            request_redraw();
        } else if (c == '\r' || c == '\n' || c == ' ') {
            if (!armed) { armed = 1; request_redraw(); }
            else start_install();
        }
    } else if ((page == PAGE_DONE && install_state == 2) ||
               page == PAGE_ERROR || (page == PAGE_DONE && install_state == 3)) {
        if (c == '\r' || c == '\n' || c == ' ') {
            if (page == PAGE_DONE && install_state == 2) power_reboot();
            else { page = PAGE_DISKS; request_redraw(); }
        }
    }
}

int installer_mode_enabled(void) {
    fs_stat_t info;
    return fs_stat(INSTALLER_MARKER, &info);
}

int installer_open(void) {
    if (window_open) {
        wm_bring_to_front(&window);
        return 1;
    }
    page = PAGE_LANGUAGE;
    selected = -1;
    armed = 0;
    install_state = 0;
    install_error = 0;
    load_flags();
    window = (Window){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, tr(TR_INSTALLER_TITLE),
                      1, 1, draw, key, mouse, 0, 0};
    window.fullscreen = 1;
    if (wm_register_window(&window) < 0) return 0;
    wm_bring_to_front(&window);
    window_open = 1;
    request_redraw();
    return 1;
}
