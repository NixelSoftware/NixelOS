#include "clipboard.h"

static char clipboard_data[CLIPBOARD_MAX_BYTES];
static uint32_t clipboard_size;

uint32_t clipboard_length(void) {
    return clipboard_size;
}

uint32_t clipboard_set(const char* data, uint32_t length) {
    if (!data && length) return 0;
    if (length > CLIPBOARD_MAX_BYTES) length = CLIPBOARD_MAX_BYTES;
    for (uint32_t i = 0; i < length; i++) clipboard_data[i] = data[i];
    clipboard_size = length;
    return length;
}

uint32_t clipboard_get(char* out, uint32_t capacity) {
    uint32_t total = clipboard_size;
    uint32_t copy = total < capacity ? total : capacity;
    if (out) {
        for (uint32_t i = 0; i < copy; i++) out[i] = clipboard_data[i];
        if (capacity > copy) out[copy] = '\0';
    }
    return total;
}
