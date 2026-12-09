#include "i18n.h"
#include "../../../kernel/types.h"
#include "../../../kernel/fs.h"
#include "../../../kernel/keyboard.h"

static uint32_t i18n_hash(const char* text) __attribute__((unused));
static int i18n_equal(const char* a, const char* b) __attribute__((unused));

static uint32_t i18n_hash(const char* text) {
    uint32_t value = 2166136261u;
    while (text && *text) {
        value ^= (uint8_t)*text++;
        value *= 16777619u;
    }
    return value;
}

static int i18n_equal(const char* a, const char* b) {
    if (!a || !b) return a == b;
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

#include "../../include/locale_data.h"

static int current_locale = I18N_DEFAULT_INDEX;

const char* tr(const char* id) {
    if (!id) return "";
    if (current_locale >= 0 && current_locale < I18N_LOCALE_COUNT) {
        const char* value = i18n_locales[current_locale].lookup(id);
        if (value) return value;
    }
    const char* value = i18n_locales[0].lookup(id);
    return value ? value : id;
}

int i18n_set_locale(const char* name) {
    for (int i = 0; i < I18N_LOCALE_COUNT; i++) {
        if (i18n_equal(name, i18n_locales[i].name)) {
            current_locale = i;
            return 1;
        }
    }
    return 0;
}

const char* i18n_locale_name(void) {
    if (current_locale < 0 || current_locale >= I18N_LOCALE_COUNT) return "en";
    return i18n_locales[current_locale].name;
}

int i18n_locale_is(const char* name) {
    return i18n_equal(name, i18n_locale_name());
}

static int read_locale(const char* path, char* out, unsigned capacity) {
    if (!path || !out || capacity < 2) return 0;
    int size = fs_read_file(path, (uint8_t*)out, capacity - 1);
    if (size <= 0) return 0;
    out[size] = 0;
    while (size > 0 && (out[size - 1] == '\n' || out[size - 1] == '\r' ||
                        out[size - 1] == ' ' || out[size - 1] == '\t'))
        out[--size] = 0;
    return size > 0;
}

void i18n_load(void) {
    char path[FS_MAX_PATH], name[24];
    if (fs_home_path("/.config/locale", path) && read_locale(path, name, sizeof(name))) {
        if (i18n_set_locale(name)) return;
    }
    if (read_locale("/etc/locale", name, sizeof(name)))
        i18n_set_locale(name);
}

int i18n_save_user(void) {
    char directory[FS_MAX_PATH], path[FS_MAX_PATH];
    if (!fs_home_path("/.config", directory)) return 0;
    fs_mkdir(directory);
    if (!fs_home_path("/.config/locale", path)) return 0;
    const char* name = i18n_locale_name();
    unsigned length = 0;
    while (name[length]) length++;
    return fs_write_file(path, (const uint8_t*)name, length) == (int)length;
}

int i18n_save_system(void) {
    const char* name = i18n_locale_name();
    unsigned length = 0;
    while (name[length]) length++;
    return fs_write_file("/etc/locale", (const uint8_t*)name, length) == (int)length;
}

void i18n_apply_keymap(void) {
    const char* name = "en-us";
    if (i18n_locale_is("pt_BR")) name = "pt-br";
    else if (i18n_locale_is("el")) name = "el";
    else if (i18n_locale_is("ru")) name = "ru";
    else if (i18n_locale_is("ar")) name = "ar";
    else if (i18n_locale_is("fa")) name = "fa";
    unsigned length = 0;
    while (name[length]) length++;
    if (keyboard_load_layout(name))
        fs_write_file("/etc/keymap", (const uint8_t*)name, length);
}
