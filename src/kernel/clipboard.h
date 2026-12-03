#ifndef KERNEL_CLIPBOARD_H
#define KERNEL_CLIPBOARD_H

#include "types.h"

#define CLIPBOARD_MAX_BYTES 8192u

uint32_t clipboard_length(void);
uint32_t clipboard_set(const char* data, uint32_t length);
uint32_t clipboard_get(char* out, uint32_t capacity);

#endif
